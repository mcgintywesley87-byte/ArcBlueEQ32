#include "RemovableDrives.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <winioctl.h>
#endif

namespace arcblue::drives
{
juce::String Drive::kindText() const
{
    switch (kind)
    {
        case Kind::usbDrive:     return "USB drive";
        case Kind::sdCard:       return "SD card";
        case Kind::usbHardDrive: return "USB hard drive";
        case Kind::removable:    return "removable drive";
    }
    return {};
}

juce::String Drive::displayName() const
{
    const bool isLetter = root.length() <= 3 && root.length() >= 2 && root[1] == ':';   // "E:\"
    auto name = isLetter ? root.substring (0, 2)
                         : (label.isNotEmpty() ? juce::String() : root.fromLastOccurrenceOf ("/", false, false));
    if (label.isNotEmpty())
        name << (name.isNotEmpty() ? "  " : "") << label;
    if (! hasMedia)
        return name + "  (" + (kind == Kind::sdCard || kind == Kind::removable ? juce::String ("card slot") : kindText()) + " - nothing inserted)";
    return name + "  (" + kindText() + ")";
}

juce::Array<Drive> classifyWindows (const juce::Array<WinProbe>& probes, const juce::String& systemRoot)
{
    juce::Array<Drive> out;
    for (const auto& p : probes)
    {
        const bool isSystem = systemRoot.isNotEmpty()
                           && p.root.trimCharactersAtEnd ("\\").equalsIgnoreCase (systemRoot.trimCharactersAtEnd ("\\"));
        Drive d;
        d.root = p.root;
        d.label = p.label;
        d.hasMedia = p.volumeOk;

        if (p.driveType == kDriveRemovable && ! isSystem)
        {
            d.kind = p.bus == WinProbe::Bus::usb ? Drive::Kind::usbDrive
                   : p.bus == WinProbe::Bus::sd  ? Drive::Kind::sdCard
                                                 : Drive::Kind::removable;
            out.add (d);
        }
        else if (p.driveType == kDriveFixed && p.bus == WinProbe::Bus::usb && ! isSystem && p.volumeOk)
        {
            d.kind = Drive::Kind::usbHardDrive;
            out.add (d);
        }
    }
    std::sort (out.begin(), out.end(), [] (const Drive& a, const Drive& b) { return a.root.compareIgnoreCase (b.root) < 0; });
    return out;
}

bool anyOptical (const juce::Array<WinProbe>& probes)
{
    for (const auto& p : probes)
        if (p.driveType == kDriveCdrom)
            return true;
    return false;
}

juce::String baseBlockDevice (const juce::String& devicePath)
{
    auto name = devicePath.fromLastOccurrenceOf ("/", false, false);
    if (name.startsWith ("mmcblk") || name.startsWith ("nvme") || name.startsWith ("loop"))
    {
        // mmcblk0p1 / nvme0n1p2: strip the trailing "pN"
        const int p = name.lastIndexOfChar ('p');
        if (p > 0 && name.substring (p + 1).containsOnly ("0123456789") && name.substring (p + 1).isNotEmpty()
            && juce::CharacterFunctions::isDigit (name[p - 1]))
            return name.substring (0, p);
        return name;
    }
    // sdb1 -> sdb
    return name.trimCharactersAtEnd ("0123456789");
}

namespace
{
    juce::String unescapeMountField (const juce::String& s)
    {
        // /proc/mounts escapes space, tab, newline and backslash as \040 \011 \012 \134
        return s.replace ("\\040", " ").replace ("\\011", "\t").replace ("\\012", "\n").replace ("\\134", "\\");
    }
}

juce::Array<Drive> parseLinuxMounts (const juce::String& procMounts,
                                     const std::function<bool (const juce::String&)>& isRemovableDevice)
{
    static const juce::StringArray okTypes { "vfat", "exfat", "ntfs", "ntfs3", "fuseblk", "ext2", "ext3", "ext4",
                                             "hfsplus", "btrfs", "xfs", "f2fs", "msdos" };
    juce::Array<Drive> out;
    for (const auto& rawLine : juce::StringArray::fromLines (procMounts))
    {
        const auto fields = juce::StringArray::fromTokens (rawLine.trim(), " \t", {});
        if (fields.size() < 3)
            continue;
        const auto device = unescapeMountField (fields[0]);
        const auto mountPoint = unescapeMountField (fields[1]);
        const auto type = fields[2];
        if (! device.startsWith ("/dev/") || ! okTypes.contains (type))
            continue;
        if (! (mountPoint.startsWith ("/media/") || mountPoint.startsWith ("/run/media/") || mountPoint.startsWith ("/mnt/")))
            continue;
        if (isRemovableDevice && ! isRemovableDevice (device))
            continue;

        Drive d;
        d.root = mountPoint;
        d.label = juce::File (mountPoint).getFileName();
        d.kind = baseBlockDevice (device).startsWith ("mmcblk") ? Drive::Kind::sdCard : Drive::Kind::usbDrive;
        d.hasMedia = true;
        bool dup = false;
        for (const auto& e : out)
            dup = dup || e.root == d.root;
        if (! dup)
            out.add (d);
    }
    return out;
}

juce::String signature (const juce::Array<Drive>& drives)
{
    juce::StringArray parts;
    for (const auto& d : drives)
        parts.add (d.root + "|" + d.label + "|" + juce::String ((int) d.kind) + "|" + juce::String ((int) d.hasMedia));
    return parts.joinIntoString (";");
}

juce::Array<juce::File> findMediaFiles (const juce::File& root, const juce::StringArray& extensions,
                                        int maxFiles, int maxDepth, const std::function<bool()>& shouldStop)
{
    juce::Array<juce::File> out;
    juce::StringArray exts;
    for (auto e : extensions)
        exts.add (e.trimCharactersAtStart ("*.").toLowerCase());

    static const juce::StringArray skipFolders { "system volume information", "$recycle.bin", "recycler", "found.000",
                                                 "lost+found", ".trashes", ".spotlight-v100", ".fseventsd", "android" };

    std::function<void (const juce::File&, int)> walk = [&] (const juce::File& dir, int depth)
    {
        if (out.size() >= maxFiles || (shouldStop && shouldStop()))
            return;
        auto children = dir.findChildFiles (juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles, false, "*");
        std::sort (children.begin(), children.end(),
                   [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        for (const auto& c : children)
        {
            if (out.size() >= maxFiles || (shouldStop && shouldStop()))
                return;
            if (c.isDirectory())
            {
                if (depth < maxDepth && ! c.getFileName().startsWithChar ('.')
                    && ! skipFolders.contains (c.getFileName().toLowerCase()))
                    walk (c, depth + 1);
            }
            else if (exts.contains (c.getFileExtension().trimCharactersAtStart (".").toLowerCase()))
            {
                out.add (c);
            }
        }
    };
    if (root.isDirectory())
        walk (root, 0);
    return out;
}

//==============================================================================
#if JUCE_WINDOWS
namespace
{
    WinProbe::Bus queryBus (wchar_t letter)
    {
        wchar_t path[] = L"\\\\.\\X:";
        path[4] = letter;
        // Access 0 = query only: no admin rights needed and the drive is not spun up for reading.
        HANDLE h = CreateFileW (path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return WinProbe::Bus::unknown;

        STORAGE_PROPERTY_QUERY query {};
        query.PropertyId = StorageDeviceProperty;
        query.QueryType = PropertyStandardQuery;
        alignas (8) BYTE buffer[1024] {};
        DWORD bytes = 0;
        auto bus = WinProbe::Bus::unknown;
        if (DeviceIoControl (h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof (query), buffer, sizeof (buffer), &bytes, nullptr)
            && bytes >= sizeof (STORAGE_DEVICE_DESCRIPTOR))
        {
            const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*> (buffer);
            switch (desc->BusType)
            {
                case BusTypeUsb: bus = WinProbe::Bus::usb; break;
                case BusTypeSd:
                case BusTypeMmc: bus = WinProbe::Bus::sd; break;
                default:         bus = WinProbe::Bus::other; break;
            }
        }
        CloseHandle (h);
        return bus;
    }

    juce::Array<WinProbe> probeWindows (bool withDetails)
    {
        juce::Array<WinProbe> out;
        // No "insert a disk" error boxes for empty card readers.
        DWORD oldMode = 0;
        SetThreadErrorMode (SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);
        const DWORD mask = GetLogicalDrives();
        for (int i = 2; i < 26; ++i) // C: ... Z:  (A: / B: are floppies)
        {
            if ((mask & (1u << i)) == 0)
                continue;
            const wchar_t letter = (wchar_t) (L'A' + i);
            wchar_t root[] = L"X:\\";
            root[0] = letter;
            WinProbe p;
            p.root = juce::String (root);
            p.driveType = GetDriveTypeW (root);
            if (withDetails && (p.driveType == kDriveRemovable || p.driveType == kDriveFixed))
            {
                p.bus = queryBus (letter);
                wchar_t label[MAX_PATH + 1] {};
                p.volumeOk = GetVolumeInformationW (root, label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) != 0;
                p.label = juce::String (label).trim();
            }
            out.add (p);
        }
        SetThreadErrorMode (oldMode, nullptr);
        return out;
    }
}
#endif

juce::Array<Drive> findRemovableDrives()
{
    const auto testDir = juce::SystemStats::getEnvironmentVariable ("ARCBLUE_TEST_REMOVABLE_DIR", {});
    if (testDir.isNotEmpty())
    {
        juce::Array<Drive> out;
        if (juce::File (testDir).isDirectory())
        {
            Drive d;
            d.root = testDir;
            d.label = juce::File (testDir).getFileName();
            d.kind = Drive::Kind::usbDrive;
            out.add (d);
        }
        return out;
    }

   #if JUCE_WINDOWS
    wchar_t sysDir[MAX_PATH] {};
    GetWindowsDirectoryW (sysDir, MAX_PATH);
    return classifyWindows (probeWindows (true), juce::String (sysDir).substring (0, 3));
   #elif JUCE_LINUX || JUCE_BSD
    const auto mounts = juce::File ("/proc/mounts").loadFileAsString();
    return parseLinuxMounts (mounts, [] (const juce::String& device)
    {
        const auto base = baseBlockDevice (device);
        const juce::File sys ("/sys/block/" + base);
        if (sys.getChildFile ("removable").loadFileAsString().trim() == "1")
            return true;
        // USB hard drives report removable=0: check that the device hangs off a USB bus.
        return sys.getLinkedTarget().getFullPathName().contains ("/usb") || base.startsWith ("mmcblk");
    });
   #else
    return {};
   #endif
}

bool hasOpticalDrive()
{
    if (juce::SystemStats::getEnvironmentVariable ("ARCBLUE_TEST_DVD_DIR", {}).isNotEmpty())
        return true;
   #if JUCE_WINDOWS
    return anyOptical (probeWindows (false));
   #elif JUCE_LINUX || JUCE_BSD
    juce::Array<juce::File> blocks;
    juce::File ("/sys/block").findChildFiles (blocks, juce::File::findDirectories | juce::File::findFiles, false, "sr*");
    return ! blocks.isEmpty();
   #else
    juce::Array<juce::File> roots;
    juce::File::findFileSystemRoots (roots);
    for (auto& r : roots)
        if (r.isOnCDRomDrive())
            return true;
    return false;
   #endif
}
} // namespace arcblue::drives
