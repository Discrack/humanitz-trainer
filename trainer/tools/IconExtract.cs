// Extracts the first RT_GROUP_ICON of an exe into a multi-resolution .ico file.
// Usage: IconExtract.exe <source.exe> <out.ico>
using System;
using System.IO;
using System.Runtime.InteropServices;

static class IconExtract
{
    const uint LOAD_LIBRARY_AS_DATAFILE = 0x2, LOAD_LIBRARY_AS_IMAGE_RESOURCE = 0x20;
    static readonly IntPtr RT_ICON = (IntPtr)3, RT_GROUP_ICON = (IntPtr)14;

    delegate bool EnumResNameProc(IntPtr hModule, IntPtr type, IntPtr name, IntPtr param);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern bool EnumResourceNames(IntPtr mod, IntPtr type, EnumResNameProc cb, IntPtr param);
    [DllImport("kernel32.dll")] static extern IntPtr FindResource(IntPtr mod, IntPtr name, IntPtr type);
    [DllImport("kernel32.dll")] static extern IntPtr LoadResource(IntPtr mod, IntPtr res);
    [DllImport("kernel32.dll")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32.dll")] static extern uint SizeofResource(IntPtr mod, IntPtr res);

    static byte[] Res(IntPtr mod, IntPtr name, IntPtr type)
    {
        IntPtr r = FindResource(mod, name, type);
        if (r == IntPtr.Zero) return null;
        byte[] b = new byte[SizeofResource(mod, r)];
        Marshal.Copy(LockResource(LoadResource(mod, r)), b, 0, b.Length);
        return b;
    }

    static int Main(string[] args)
    {
        IntPtr mod = LoadLibraryEx(args[0], IntPtr.Zero, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (mod == IntPtr.Zero) { Console.WriteLine("cannot load " + args[0]); return 1; }
        IntPtr group = IntPtr.Zero;
        EnumResourceNames(mod, RT_GROUP_ICON, (m, t, n, p) => { group = n; return false; }, IntPtr.Zero);
        if (group == IntPtr.Zero) { Console.WriteLine("no icon group"); return 1; }
        // GRPICONDIR: reserved(2) type(2) count(2) then GRPICONDIRENTRY[14]: w h colors res planes(2) bpp(2) size(4) id(2)
        byte[] grp = Res(mod, group, RT_GROUP_ICON);
        int count = BitConverter.ToUInt16(grp, 4);
        byte[][] images = new byte[count][];
        for (int i = 0; i < count; i++)
            images[i] = Res(mod, (IntPtr)BitConverter.ToUInt16(grp, 6 + i * 14 + 12), RT_ICON);
        using (BinaryWriter w = new BinaryWriter(File.Create(args[1])))
        {
            w.Write((ushort)0); w.Write((ushort)1); w.Write((ushort)count);
            int offset = 6 + count * 16;
            for (int i = 0; i < count; i++)
            {
                w.Write(grp, 6 + i * 14, 12);           // w h colors res planes bpp size
                w.Write(offset);                          // ICONDIRENTRY uses a file offset instead of an id
                offset += images[i].Length;
            }
            foreach (byte[] img in images) w.Write(img);
        }
        Console.WriteLine("wrote " + count + " images");
        for (int i = 0; i < count; i++)
        {
            int wpx = grp[6 + i * 14] == 0 ? 256 : grp[6 + i * 14];
            Console.WriteLine("  " + wpx + "px, " + BitConverter.ToUInt16(grp, 6 + i * 14 + 6) + "bpp");
        }
        return 0;
    }
}
