using System; using System.Collections.Generic; using System.Runtime.InteropServices;
namespace AB {
[ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] public class MMDevEnum {}
[ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IMMDeviceEnumerator { int EnumAudioEndpoints(int flow, int mask, out IMMDeviceCollection c); int GetDefaultAudioEndpoint(int flow, int role, out IMMDevice d); int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string id, out IMMDevice d); }
[ComImport, Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IMMDeviceCollection { int GetCount(out uint n); int Item(uint i, out IMMDevice d); }
[ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IMMDevice { int Activate(ref Guid iid, int ctx, IntPtr p, [MarshalAs(UnmanagedType.IUnknown)] out object o); int OpenPropertyStore(int a, out IntPtr ps); int GetId([MarshalAs(UnmanagedType.LPWStr)] out string id); int GetState(out int s); }
[ComImport, Guid("C02216F6-8C67-4B5B-9D00-D008E73E0064"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IAudioMeterInformation { int GetPeakValue(out float p); }
public static class Meter {
  public static Dictionary<string,float> Sample(int ms) {
    var e = (IMMDeviceEnumerator)(new MMDevEnum());
    IMMDeviceCollection c; e.EnumAudioEndpoints(0, 1, out c); uint n; c.GetCount(out n);
    var meters = new Dictionary<string, IAudioMeterInformation>(); var peak = new Dictionary<string,float>();
    Guid iid = typeof(IAudioMeterInformation).GUID;
    for (uint i = 0; i < n; i++) { IMMDevice d; c.Item(i, out d); string id; d.GetId(out id); object o; d.Activate(ref iid, 23, IntPtr.Zero, out o); meters[id] = (IAudioMeterInformation)o; peak[id] = 0; }
    var sw = System.Diagnostics.Stopwatch.StartNew();
    while (sw.ElapsedMilliseconds < ms) { foreach (var k in new List<string>(meters.Keys)) { float p; meters[k].GetPeakValue(out p); if (p > peak[k]) peak[k] = p; } System.Threading.Thread.Sleep(5); }
    return peak;
  }
}}
