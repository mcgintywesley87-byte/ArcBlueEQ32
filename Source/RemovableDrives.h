#pragma once

#include <juce_core/juce_core.h>

#include <functional>

// USB flash drives, SD cards and USB hard drives the media deck can play from, plus optical-drive
// detection (the deck hides its Play disc items on PCs without one). Standalone only.
namespace arcblue::drives
{
struct Drive
{
    enum class Kind { usbDrive, sdCard, removable, usbHardDrive };

    juce::String root;          // "E:\" on Windows, the mount folder on Linux
    juce::String label;         // volume label (may be empty)
    Kind kind = Kind::removable;
    bool hasMedia = true;       // false = a card reader / slot with nothing in it

    juce::String kindText() const;
    /** "E:  SANDISK  (USB drive)" / "F:  (SD card slot - no card)" */
    juce::String displayName() const;
    juce::File getRootFolder() const { return juce::File (root); }
};

//==============================================================================
// Pure helpers (unit-tested on the box)

/** Facts about one Windows drive letter, as read by GetDriveTypeW / IOCTL_STORAGE_QUERY_PROPERTY / GetVolumeInformationW. */
struct WinProbe
{
    juce::String root;          // "E:\"
    unsigned driveType = 0;     // GetDriveTypeW result
    enum class Bus { unknown, usb, sd, other } bus = Bus::unknown;
    bool volumeOk = false;      // GetVolumeInformationW succeeded (= media inserted)
    juce::String label;
};

// GetDriveTypeW values (winbase.h) so the logic builds and is tested off Windows.
inline constexpr unsigned kDriveRemovable = 2, kDriveFixed = 3, kDriveRemote = 4, kDriveCdrom = 5;

/** DRIVE_REMOVABLE -> USB drive / SD card; DRIVE_FIXED on the USB bus (not the system drive) -> USB hard drive.
    Optical, network and internal fixed drives are left out. Sorted by root. */
juce::Array<Drive> classifyWindows (const juce::Array<WinProbe>& probes, const juce::String& systemRoot);

/** True when any probe is DRIVE_CDROM. */
bool anyOptical (const juce::Array<WinProbe>& probes);

/** Linux: parses /proc/mounts and keeps real file systems mounted under /media, /run/media or /mnt
    whose block device `isRemovableDevice` reports as removable / USB / SD. Optical (iso9660, udf) is left out. */
juce::Array<Drive> parseLinuxMounts (const juce::String& procMounts,
                                     const std::function<bool (const juce::String& device)>& isRemovableDevice);

/** Base block device for a partition: "/dev/sdb1" -> "sdb", "/dev/mmcblk0p1" -> "mmcblk0", "/dev/nvme0n1p2" -> "nvme0n1". */
juce::String baseBlockDevice (const juce::String& devicePath);

/** Stable text for "did the set of drives change?" checks. */
juce::String signature (const juce::Array<Drive>&);

/** Media files under `root` (sorted, case-insensitive), skipping hidden / system folders.
    Stops at `maxFiles`, at `maxDepth` folder levels, or when `shouldStop` returns true. */
juce::Array<juce::File> findMediaFiles (const juce::File& root, const juce::StringArray& extensions,
                                        int maxFiles = 5000, int maxDepth = 8,
                                        const std::function<bool()>& shouldStop = {});

//==============================================================================
// Live system queries

/** USB flash drives, SD cards and USB hard drives that are attached now (no optical drives).
    Test hook: ARCBLUE_TEST_REMOVABLE_DIR=<folder> pretends that folder is a USB drive. */
juce::Array<Drive> findRemovableDrives();

/** True if this PC has a CD / DVD drive (ARCBLUE_TEST_DVD_DIR counts as one, for box tests). */
bool hasOpticalDrive();
} // namespace arcblue::drives
