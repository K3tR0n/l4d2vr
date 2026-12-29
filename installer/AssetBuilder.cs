// Builds the hands, the arms and the sight texture out of the files of the installed game and
// of SteamVR, on the computer of the player. Those files belong to Valve and are not shipped
// with the mod. Install.ps1 compiles this file with the C# 5 compiler that is part of Windows,
// so only old language features are used. Does the same as tools/bake_hands.py and
// tools/bake_arms.py, which describe the file format.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace L4D2VR
{
    public struct Vec
    {
        public double X, Y, Z;
        public Vec(double x, double y, double z) { X = x; Y = y; Z = z; }
        public static Vec operator +(Vec a, Vec b) { return new Vec(a.X + b.X, a.Y + b.Y, a.Z + b.Z); }
        public static Vec operator -(Vec a, Vec b) { return new Vec(a.X - b.X, a.Y - b.Y, a.Z - b.Z); }
        public static Vec operator *(Vec a, double s) { return new Vec(a.X * s, a.Y * s, a.Z * s); }
        public double Dot(Vec b) { return X * b.X + Y * b.Y + Z * b.Z; }
        public Vec Cross(Vec b) { return new Vec(Y * b.Z - Z * b.Y, Z * b.X - X * b.Z, X * b.Y - Y * b.X); }
        public double Length { get { return Math.Sqrt(Dot(this)); } }
        public Vec Unit { get { return this * (1.0 / Length); } }
    }

    // Three rows and four columns, the last column is the position
    public class Mat
    {
        public double[,] M = new double[3, 4];

        public static Mat Columns(Vec x, Vec y, Vec z, Vec origin)
        {
            Mat r = new Mat();
            Vec[] c = { x, y, z, origin };
            for (int i = 0; i < 4; ++i) { r.M[0, i] = c[i].X; r.M[1, i] = c[i].Y; r.M[2, i] = c[i].Z; }
            return r;
        }
        public static Mat Read(byte[] data, int at)
        {
            Mat r = new Mat();
            for (int i = 0; i < 12; ++i)
                r.M[i / 4, i % 4] = BitConverter.ToSingle(data, at + 4 * i);
            return r;
        }
        public Vec Origin { get { return new Vec(M[0, 3], M[1, 3], M[2, 3]); } }
        public Vec Rotate(Vec v)
        {
            return new Vec(M[0, 0] * v.X + M[0, 1] * v.Y + M[0, 2] * v.Z,
                M[1, 0] * v.X + M[1, 1] * v.Y + M[1, 2] * v.Z,
                M[2, 0] * v.X + M[2, 1] * v.Y + M[2, 2] * v.Z);
        }
        // Without the position
        public Mat Times(Mat b)
        {
            Mat r = new Mat();
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    for (int k = 0; k < 3; ++k)
                        r.M[i, j] += M[i, k] * b.M[k, j];
            return r;
        }
        public Mat Transposed()
        {
            Mat r = new Mat();
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    r.M[i, j] = M[j, i];
            return r;
        }
        public Mat Inverse()
        {
            double a = M[0, 0], b = M[0, 1], c = M[0, 2], d = M[1, 0], e = M[1, 1], f = M[1, 2], g = M[2, 0], h = M[2, 1], i = M[2, 2];
            double s = 1.0 / (a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g));
            Mat r = new Mat();
            r.M[0, 0] = (e * i - f * h) * s; r.M[0, 1] = (c * h - b * i) * s; r.M[0, 2] = (b * f - c * e) * s;
            r.M[1, 0] = (f * g - d * i) * s; r.M[1, 1] = (a * i - c * g) * s; r.M[1, 2] = (c * d - a * f) * s;
            r.M[2, 0] = (d * h - e * g) * s; r.M[2, 1] = (b * g - a * h) * s; r.M[2, 2] = (a * e - b * d) * s;
            Vec o = r.Rotate(Origin);
            r.M[0, 3] = -o.X; r.M[1, 3] = -o.Y; r.M[2, 3] = -o.Z;
            return r;
        }
        public void Write(BinaryWriter w)
        {
            for (int i = 0; i < 12; ++i)
                w.Write((float)M[i / 4, i % 4]);
        }
    }

    // Four floats per pixel: blue, green, red, alpha
    public class Picture
    {
        public int Width, Height;
        public float[] Data;
        public Picture(int width, int height) { Width = width; Height = height; Data = new float[width * height * 4]; }

        public static Picture Decode(byte[] file)
        {
            using (MemoryStream stream = new MemoryStream(file))
            using (Bitmap bitmap = new Bitmap(stream))
            {
                Picture result = new Picture(bitmap.Width, bitmap.Height);
                BitmapData bits = bitmap.LockBits(new Rectangle(0, 0, bitmap.Width, bitmap.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                byte[] row = new byte[bitmap.Width * 4];
                for (int y = 0; y < bitmap.Height; ++y)
                {
                    Marshal.Copy(new IntPtr(bits.Scan0.ToInt64() + (long)y * bits.Stride), row, 0, row.Length);
                    for (int i = 0; i < row.Length; ++i)
                        result.Data[y * row.Length + i] = row[i];
                }
                bitmap.UnlockBits(bits);
                return result;
            }
        }

        static double Lanczos(double x)
        {
            if (x == 0.0) return 1.0;
            if (Math.Abs(x) >= 3.0) return 0.0;
            double p = Math.PI * x;
            return 3.0 * Math.Sin(p) * Math.Sin(p / 3.0) / (p * p);
        }
        static void Weights(int from, int to, int target, int size, out int[] first, out float[][] weights)
        {
            double scale = (double)(to - from) / target, filter = Math.Max(scale, 1.0), support = 3.0 * filter;
            first = new int[target];
            weights = new float[target][];
            for (int i = 0; i < target; ++i)
            {
                double center = from + (i + 0.5) * scale;
                int low = Math.Max(from, (int)(center - support + 0.5)), high = Math.Min(to, (int)(center + support + 0.5));
                float[] w = new float[high - low];
                double sum = 0.0;
                for (int k = 0; k < w.Length; ++k) { double v = Lanczos((low + k + 0.5 - center) / filter); w[k] = (float)v; sum += v; }
                for (int k = 0; k < w.Length; ++k) w[k] = (float)(w[k] / sum);
                first[i] = low;
                weights[i] = w;
            }
        }
        // A part of the picture in another size
        public Picture Resize(int x0, int y0, int x1, int y1, int width, int height)
        {
            int[] first;
            float[][] weights;
            Weights(x0, x1, width, Width, out first, out weights);
            Picture wide = new Picture(width, Height);
            for (int y = y0; y < y1; ++y)
                for (int x = 0; x < width; ++x)
                {
                    float[] w = weights[x];
                    for (int c = 0; c < 4; ++c)
                    {
                        float sum = 0.0f;
                        int at = (y * Width + first[x]) * 4 + c;
                        for (int k = 0; k < w.Length; ++k) sum += w[k] * Data[at + 4 * k];
                        wide.Data[(y * width + x) * 4 + c] = sum;
                    }
                }
            Weights(y0, y1, height, Height, out first, out weights);
            Picture result = new Picture(width, height);
            for (int y = 0; y < height; ++y)
            {
                float[] w = weights[y];
                for (int k = 0; k < w.Length; ++k)
                {
                    int from = (first[y] + k) * width * 4, to = y * width * 4;
                    for (int i = 0; i < width * 4; ++i) result.Data[to + i] += w[k] * wide.Data[from + i];
                }
            }
            return result;
        }
        public byte[] ToBytes(bool isOpaque)
        {
            byte[] result = new byte[Data.Length];
            for (int i = 0; i < Data.Length; ++i)
                result[i] = isOpaque && i % 4 == 3 ? (byte)255 : (byte)Math.Max(0.0f, Math.Min(255.0f, Data[i] + 0.5f));
            return result;
        }
    }

    public class Pak
    {
        class Entry { public byte[] Head; public string Archive; public long Offset; public int Length; }
        readonly Dictionary<string, Entry> m_Files = new Dictionary<string, Entry>();

        public Pak(string game)
        {
            foreach (string folder in new[] { "left4dead2", "left4dead2_dlc1", "left4dead2_dlc2", "left4dead2_dlc3", "update" })
            {
                string directory = Path.Combine(game, folder), path = Path.Combine(directory, "pak01_dir.vpk");
                if (!File.Exists(path))
                    continue;
                byte[] data = File.ReadAllBytes(path);
                int tree = BitConverter.ToInt32(data, 8);
                int start = BitConverter.ToInt32(data, 4) == 1 ? 12 : 28, at = start;
                string extension, place, name;
                while ((extension = Text(data, ref at)).Length > 0)
                    while ((place = Text(data, ref at)).Length > 0)
                        while ((name = Text(data, ref at)).Length > 0)
                        {
                            Entry entry = new Entry();
                            int preload = BitConverter.ToUInt16(data, at + 4), archive = BitConverter.ToUInt16(data, at + 6);
                            entry.Offset = BitConverter.ToUInt32(data, at + 8) + (archive == 0x7fff ? start + tree : 0);
                            entry.Length = BitConverter.ToInt32(data, at + 12);
                            entry.Archive = archive == 0x7fff ? path : Path.Combine(directory, "pak01_" + archive.ToString("000") + ".vpk");
                            entry.Head = new byte[preload];
                            Array.Copy(data, at + 18, entry.Head, 0, preload);
                            at += 18 + preload;
                            m_Files[(place + "/" + name + "." + extension).ToLowerInvariant()] = entry;
                        }
            }
        }
        static string Text(byte[] data, ref int at)
        {
            int end = Array.IndexOf(data, (byte)0, at);
            string value = Bin.Latin.GetString(data, at, end - at);
            at = end + 1;
            return value;
        }
        public bool Has(string name) { return m_Files.ContainsKey(name.ToLowerInvariant()); }
        public byte[] Read(string name)
        {
            Entry entry;
            if (!m_Files.TryGetValue(name.ToLowerInvariant(), out entry))
                throw new FileNotFoundException("Not in the game's files: " + name);
            byte[] result = new byte[entry.Head.Length + entry.Length];
            entry.Head.CopyTo(result, 0);
            if (entry.Length > 0)
                using (FileStream file = new FileStream(entry.Archive, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                {
                    file.Seek(entry.Offset, SeekOrigin.Begin);
                    int at = entry.Head.Length, count;
                    while (at < result.Length && (count = file.Read(result, at, result.Length - at)) > 0)
                        at += count;
                    if (at < result.Length)
                        throw new EndOfStreamException(name);
                }
            return result;
        }
    }

    static class Bin
    {
        public static readonly Encoding Latin = Encoding.GetEncoding(28591);
        public static int Int(byte[] d, int at) { return BitConverter.ToInt32(d, at); }
        public static int Short(byte[] d, int at) { return BitConverter.ToUInt16(d, at); }
        public static double Float(byte[] d, int at) { return BitConverter.ToSingle(d, at); }
        public static Vec Vector(byte[] d, int at) { return new Vec(Float(d, at), Float(d, at + 4), Float(d, at + 8)); }
        public static string String(byte[] d, int at) { return Latin.GetString(d, at, Array.IndexOf(d, (byte)0, at) - at); }
        public static void Name(BinaryWriter w, string name)
        {
            byte[] text = new byte[32];
            Encoding.ASCII.GetBytes(name, 0, name.Length, text, 0);
            w.Write(text);
        }
    }

    // Just enough to read a glTF file
    class Json
    {
        readonly string m_Text;
        int m_At;
        Json(string text) { m_Text = text; }
        public static Dictionary<string, object> Parse(string text) { return (Dictionary<string, object>)new Json(text).Value(); }
        char Next() { while (char.IsWhiteSpace(m_Text[m_At])) ++m_At; return m_Text[m_At]; }
        object Value()
        {
            char c = Next();
            if (c == '{')
            {
                Dictionary<string, object> map = new Dictionary<string, object>();
                ++m_At;
                while (Next() != '}')
                {
                    if (m_Text[m_At] == ',') { ++m_At; Next(); }
                    string key = (string)Value();
                    Next();
                    ++m_At;
                    map[key] = Value();
                }
                ++m_At;
                return map;
            }
            if (c == '[')
            {
                List<object> list = new List<object>();
                ++m_At;
                while (Next() != ']')
                {
                    if (m_Text[m_At] == ',') ++m_At;
                    list.Add(Value());
                }
                ++m_At;
                return list;
            }
            if (c == '"')
            {
                StringBuilder text = new StringBuilder();
                for (++m_At; m_Text[m_At] != '"'; ++m_At)
                {
                    if (m_Text[m_At] == '\\') ++m_At; // names have no other escapes
                    text.Append(m_Text[m_At]);
                }
                ++m_At;
                return text.ToString();
            }
            int start = m_At;
            while (m_At < m_Text.Length && ",]} \t\r\n".IndexOf(m_Text[m_At]) < 0) ++m_At;
            string word = m_Text.Substring(start, m_At - start);
            double number;
            return double.TryParse(word, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out number) ? (object)number : word;
        }
    }

    class Model
    {
        public string[] Names;
        public Dictionary<string, Vec> Bones = new Dictionary<string, Vec>();
        public int Count;
        public Vec[] Position, Normal;
        public double[] U, V, Weight;
        public int[] Bone, NumBones;
        public int[] Indices;
        public Picture Image;
    }

    public static class AssetBuilder
    {
        const int GloveTexture = 512, ArmTexture = 1024, Lower = 4;
        static readonly string[] Survivors = { "mechanic_new", "gambler_new", "coach_new", "producer_new", "bill", "francis", "louis", "zoey" };

        // The last mip of a texture, the biggest one
        static Picture ReadTexture(byte[] data)
        {
            int width = Bin.Short(data, 16), height = Bin.Short(data, 18), format = Bin.Int(data, 52);
            Picture result = new Picture(width, height);
            if (format == 13 || format == 14 || format == 15)
            {
                int block = format == 13 ? 8 : 16, at = data.Length - Math.Max(1, width / 4) * Math.Max(1, height / 4) * block;
                for (int y = 0; y < height; y += 4)
                    for (int x = 0; x < width; x += 4, at += block)
                        ReadBlock(data, at, format, result, x, y);
                return result;
            }
            int channels = format == 0 || format == 12 ? 4 : format == 2 || format == 3 ? 3 : 0;
            if (channels == 0)
                throw new InvalidDataException("Texture format " + format);
            bool isBlueFirst = format == 3 || format == 12;
            int start = data.Length - width * height * channels;
            for (int i = 0; i < width * height; ++i)
            {
                for (int c = 0; c < 3; ++c)
                    result.Data[4 * i + c] = data[start + i * channels + (isBlueFirst ? c : 2 - c)];
                result.Data[4 * i + 3] = channels == 4 ? data[start + i * channels + 3] : 255;
            }
            return result;
        }
        static void ReadBlock(byte[] d, int at, int format, Picture target, int x0, int y0)
        {
            int color = format == 13 ? at : at + 8;
            int a = Bin.Short(d, color), b = Bin.Short(d, color + 2);
            int[,] c = new int[4, 3];
            for (int i = 0; i < 2; ++i)
            {
                int v = i == 0 ? a : b;
                c[i, 0] = (v & 31) * 255 / 31; c[i, 1] = (v >> 5 & 63) * 255 / 63; c[i, 2] = (v >> 11) * 255 / 31;
            }
            for (int i = 0; i < 3; ++i)
                if (format != 13 || a > b) { c[2, i] = (2 * c[0, i] + c[1, i]) / 3; c[3, i] = (c[0, i] + 2 * c[1, i]) / 3; }
                else c[2, i] = (c[0, i] + c[1, i]) / 2;
            uint bits = BitConverter.ToUInt32(d, color + 4);
            ulong alphas = format == 13 ? 0 : BitConverter.ToUInt64(d, at);
            int[] ramp = new int[8];
            if (format == 15)
            {
                ramp[0] = d[at]; ramp[1] = d[at + 1];
                for (int i = 1; i < 7; ++i)
                    if (ramp[0] > ramp[1]) ramp[i + 1] = ((7 - i) * ramp[0] + i * ramp[1]) / 7;
                    else if (i < 5) ramp[i + 1] = ((5 - i) * ramp[0] + i * ramp[1]) / 5;
                    else ramp[i + 1] = i == 5 ? 0 : 255;
            }
            for (int i = 0; i < 16; ++i)
            {
                int x = x0 + i % 4, y = y0 + i / 4;
                if (x >= target.Width || y >= target.Height)
                    continue;
                int pixel = (y * target.Width + x) * 4, index = (int)(bits >> 2 * i & 3);
                for (int k = 0; k < 3; ++k) target.Data[pixel + k] = c[index, k];
                target.Data[pixel + 3] = format == 13 ? 255 : format == 14 ? (int)(alphas >> 4 * i & 15) * 17 : ramp[(int)(alphas >> 16 + 3 * i & 7)];
            }
        }

        // SteamVR's gloves
        public static void BuildGlove(string source, string target)
        {
            byte[] data = File.ReadAllBytes(source);
            int length = Bin.Int(data, 12), blob = 20 + length + 8;
            Dictionary<string, object> doc = Json.Parse(Encoding.UTF8.GetString(data, 20, length));
            Func<object, string, object> get = (o, key) => ((Dictionary<string, object>)o)[key];
            Func<object, int, object> item = (o, index) => ((List<object>)o)[index];
            Func<object, string, int> number = (o, key) =>
            {
                object value;
                return ((Dictionary<string, object>)o).TryGetValue(key, out value) ? (int)(double)value : 0;
            };
            Func<int, double[,]> accessor = index =>
            {
                object a = item(doc["accessors"], index), view = item(doc["bufferViews"], number(a, "bufferView"));
                int type = number(a, "componentType"), count = number(a, "count");
                string shape = (string)get(a, "type");
                int width = shape == "SCALAR" ? 1 : shape == "MAT4" ? 16 : shape[3] - '0';
                int size = type == 5126 || type == 5125 ? 4 : type == 5122 || type == 5123 ? 2 : 1;
                int stride = number(view, "byteStride");
                if (stride == 0) stride = size * width;
                int start = blob + number(view, "byteOffset") + number(a, "byteOffset");
                double[,] result = new double[count, width];
                for (int i = 0; i < count; ++i)
                    for (int k = 0; k < width; ++k)
                    {
                        int at = start + i * stride + k * size;
                        result[i, k] = type == 5126 ? (double)BitConverter.ToSingle(data, at) : type == 5125 ? (double)BitConverter.ToUInt32(data, at)
                            : type == 5123 ? (double)BitConverter.ToUInt16(data, at) : type == 5122 ? (double)BitConverter.ToInt16(data, at) : (double)data[at];
                    }
                return result;
            };

            object primitive = item(get(item(doc["meshes"], 0), "primitives"), 0), attributes = get(primitive, "attributes"), skin = item(doc["skins"], 0);
            double[,] p = accessor(number(attributes, "POSITION")), n = accessor(number(attributes, "NORMAL")), uv = accessor(number(attributes, "TEXCOORD_0"));
            double[,] joints = accessor(number(attributes, "JOINTS_0")), weights = accessor(number(attributes, "WEIGHTS_0"));
            double[,] indices = accessor(number(primitive, "indices")), inverse = accessor(number(skin, "inverseBindMatrices"));
            List<object> nodes = (List<object>)get(skin, "joints");

            object material = get(item(doc["materials"], number(primitive, "material")), "pbrMetallicRoughness");
            object texture = item(doc["textures"], number(get(material, "baseColorTexture"), "index"));
            object picture = item(doc["bufferViews"], number(item(doc["images"], number(texture, "source")), "bufferView"));
            byte[] encoded = new byte[number(picture, "byteLength")];
            Array.Copy(data, blob + number(picture, "byteOffset"), encoded, 0, encoded.Length);
            Picture image = Picture.Decode(encoded);

            using (BinaryWriter w = new BinaryWriter(File.Create(target)))
            {
                int count = p.GetLength(0);
                w.Write(Encoding.ASCII.GetBytes("VRH1"));
                w.Write(count); w.Write(indices.GetLength(0)); w.Write(nodes.Count); w.Write(GloveTexture);
                for (int i = 0; i < nodes.Count; ++i)
                {
                    Bin.Name(w, (string)get(item(doc["nodes"], (int)(double)nodes[i]), "name"));
                    for (int k = 0; k < 12; ++k) // columns first in the file
                        w.Write((float)inverse[i, k % 4 * 4 + k / 4]);
                }
                for (int i = 0; i < count; ++i)
                {
                    for (int k = 0; k < 3; ++k) w.Write((float)p[i, k]);
                    for (int k = 0; k < 3; ++k) w.Write((float)n[i, k]);
                    for (int k = 0; k < 2; ++k) w.Write((float)uv[i, k]);
                    double sum = Math.Max(1e-6, weights[i, 0] + weights[i, 1] + weights[i, 2] + weights[i, 3]);
                    for (int k = 0; k < 4; ++k) w.Write((float)(weights[i, k] / sum));
                    for (int k = 0; k < 4; ++k) w.Write((byte)joints[i, k]);
                }
                for (int i = 0; i < indices.GetLength(0); ++i) w.Write((ushort)indices[i, 0]);
                w.Write(image.Resize(0, 0, image.Width, image.Height, GloveTexture, GloveTexture).ToBytes(true));
            }
        }

        static int[] ReadTriangles(byte[] mdl, byte[] vtx, int groupSize, int numVertices)
        {
            List<int> result = new List<int>();
            int parts = Bin.Int(vtx, 28), partAt = Bin.Int(vtx, 32);
            for (int part = 0; part < parts; ++part)
            {
                int t = partAt + 8 * part, m = Bin.Int(mdl, 236) + 16 * part;
                int models = Bin.Int(vtx, t), offset = Bin.Int(vtx, t + 4), modelsAt = m + Bin.Int(mdl, m + 12);
                for (int model = 0; model < models; ++model)
                {
                    int entry = t + offset + 8 * model;
                    if (Bin.Int(vtx, entry) == 0)
                        continue;
                    int lod = entry + Bin.Int(vtx, entry + 4), o = modelsAt + 148 * model;
                    int meshes = Bin.Int(vtx, lod), meshOffset = Bin.Int(vtx, lod + 4), meshAt = Bin.Int(mdl, o + 76), first = Bin.Int(mdl, o + 84);
                    for (int mesh = 0; mesh < meshes; ++mesh)
                    {
                        int e = lod + meshOffset + 9 * mesh, groups = Bin.Int(vtx, e), start = first / 48 + Bin.Int(mdl, o + meshAt + 116 * mesh + 12);
                        for (int group = 0; group < groups; ++group)
                        {
                            int g = e + Bin.Int(vtx, e + 4) + groupSize * group;
                            int n = Bin.Int(vtx, g), vertices = g + Bin.Int(vtx, g + 4), count = Bin.Int(vtx, g + 8), at = g + Bin.Int(vtx, g + 12);
                            if (n <= 0 || n >= 70000 || count < 0 || count >= 400000 || count % 3 != 0)
                                throw new InvalidDataException("vtx");
                            for (int i = 0; i < count; ++i)
                            {
                                int index = Bin.Short(vtx, at + 2 * i);
                                if (index >= n)
                                    throw new InvalidDataException("vtx");
                                index = start + Bin.Short(vtx, vertices + 9 * index + 4);
                                if (index >= numVertices)
                                    throw new InvalidDataException("vtx");
                                result.Add(index);
                            }
                        }
                    }
                }
            }
            if (result.Count == 0)
                throw new InvalidDataException("vtx");
            return result.ToArray();
        }

        static Model ReadModel(Pak pak, string name)
        {
            byte[] mdl = pak.Read(name + ".mdl"), vvd = pak.Read(name + ".vvd"), vtx = pak.Read(name + ".dx90.vtx");
            Model model = new Model();
            int count = Bin.Int(mdl, 156), at = Bin.Int(mdl, 160);
            model.Names = new string[count];
            for (int i = 0; i < count; ++i)
            {
                int o = at + 216 * i;
                model.Names[i] = Bin.String(mdl, o + Bin.Int(mdl, o)).Replace("ValveBiped.", "");
                model.Bones[model.Names[i]] = Mat.Read(mdl, o + 96).Inverse().Origin;
            }

            int fixups = Bin.Int(vvd, 48), fixupAt = Bin.Int(vvd, 52), vertexAt = Bin.Int(vvd, 56), tangentAt = Bin.Int(vvd, 60);
            List<int> order = new List<int>();
            if (fixups == 0)
                for (int i = 0; i < (tangentAt - vertexAt) / 48; ++i) order.Add(i);
            for (int i = 0; i < fixups; ++i)
                for (int k = 0; k < Bin.Int(vvd, fixupAt + 12 * i + 8); ++k) order.Add(Bin.Int(vvd, fixupAt + 12 * i + 4) + k);
            int size = model.Count = order.Count;
            model.Position = new Vec[size]; model.Normal = new Vec[size];
            model.U = new double[size]; model.V = new double[size];
            model.Weight = new double[size * 3]; model.Bone = new int[size * 3]; model.NumBones = new int[size];
            for (int i = 0; i < size; ++i)
            {
                int o = vertexAt + 48 * order[i];
                for (int k = 0; k < 3; ++k) { model.Weight[3 * i + k] = Bin.Float(vvd, o + 4 * k); model.Bone[3 * i + k] = vvd[o + 12 + k]; }
                model.NumBones[i] = vvd[o + 15];
                model.Position[i] = Bin.Vector(vvd, o + 16);
                model.Normal[i] = Bin.Vector(vvd, o + 28);
                model.U[i] = Bin.Float(vvd, o + 40);
                model.V[i] = Bin.Float(vvd, o + 44);
            }
            // The groups are bigger in newer files
            try { model.Indices = ReadTriangles(mdl, vtx, 33, size); }
            catch (Exception) { model.Indices = ReadTriangles(mdl, vtx, 25, size); }

            int textureAt = Bin.Int(mdl, 208);
            string material = Bin.String(mdl, textureAt + Bin.Int(mdl, textureAt)), path = "";
            for (int i = 0; i < Bin.Int(mdl, 212); ++i)
            {
                string folder = Bin.String(mdl, Bin.Int(mdl, Bin.Int(mdl, 216) + 4 * i));
                path = ("materials/" + folder + material + ".vmt").Replace('\\', '/').Replace("//", "/");
                if (pak.Has(path))
                    break;
            }
            Match texture = Regex.Match(Bin.Latin.GetString(pak.Read(path)), "\\$basetexture\"?\\s+\"?([^\"\\s]+)", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
            model.Image = ReadTexture(pak.Read("materials/" + texture.Groups[1].Value.Replace('\\', '/') + ".vtf"));
            return model;
        }

        static Mat RotationBetween(Vec a, Vec b)
        {
            a = a.Unit; b = b.Unit;
            Vec v = a.Cross(b);
            double c = a.Dot(b);
            Mat k = Mat.Columns(new Vec(0, v.Z, -v.Y), new Vec(-v.Z, 0, v.X), new Vec(v.Y, -v.X, 0), new Vec());
            Mat square = k.Times(k), result = new Mat();
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    result.M[i, j] = (i == j ? 1 : 0) + k.M[i, j] + square.M[i, j] / (1 + c);
            return result;
        }
        // Like HandArmFrame in vr_hands_mesh.cpp
        static Mat Frame(Vec origin, Vec z, Vec x)
        {
            z = z.Unit;
            x = (x - z * x.Dot(z)).Unit;
            return Mat.Columns(x, z.Cross(x), z, origin);
        }
        static Mat HandAxes(Vec wrist, Vec index, Vec middle, Vec pinky)
        {
            return Frame(new Vec(), middle - wrist, index - pinky);
        }

        class Finger { public Vec Head, End; public Mat Matrix, Turned; public string Joint; }

        // The arm of a survivor, bent into the pose of SteamVR's skeleton so that the fingers move like
        // the ones of the gloves
        static void BuildArm(Model model, string side, string glovePath, string target)
        {
            string S = side == "left" ? "L" : "R", s = S.ToLowerInvariant();
            byte[] glove = File.ReadAllBytes(glovePath);
            List<string> order = new List<string>();
            Dictionary<string, Mat> inverse = new Dictionary<string, Mat>();
            Dictionary<string, Vec> joint = new Dictionary<string, Vec>();
            for (int i = 0; i < Bin.Int(glove, 12); ++i)
            {
                string name = Bin.String(glove, 20 + 80 * i);
                inverse[name] = Mat.Read(glove, 20 + 80 * i + 32);
                joint[name] = inverse[name].Inverse().Origin;
                if (name != "Root") order.Add(name);
            }
            Func<string, Vec> source = bone => model.Bones["Bip01_" + S + "_" + bone];

            string wrist = "wrist_" + s;
            Vec sw = source("Hand"), si = source("Finger1"), sm = source("Finger2"), sp = source("Finger4");
            Vec tw = joint[wrist], ti = joint["finger_index_0_" + s], tm = joint["finger_middle_0_" + s], tp = joint["finger_pinky_0_" + s];
            Mat rotation = HandAxes(tw, ti, tm, tp).Times(HandAxes(sw, si, sm, sp).Transposed());
            double scale = 0.5 * ((tm - tw).Length / (sm - sw).Length + (ti - tp).Length / (si - sp).Length);
            Func<Vec, Vec> hand = p => tw + rotation.Rotate(p - sw) * scale;

            string[] fingerNames = { "thumb", "index", "middle", "ring", "pinky" };
            Dictionary<string, Finger> maps = new Dictionary<string, Finger>();
            for (int digit = 0; digit < 5; ++digit)
            {
                string[] own = { "Finger" + digit, "Finger" + digit + "1", "Finger" + digit + "2" };
                Vec[] heads = { source(own[0]), source(own[1]), source(own[2]), new Vec() }, ends = new Vec[4];
                string lastBone = "Bip01_" + S + "_" + own[2];
                Vec direction = (heads[2] - heads[1]).Unit, sum = new Vec();
                double reach = double.MinValue;
                int used = 0;
                for (int i = 0; i < model.Count; ++i)
                {
                    if (model.Weight[3 * i] <= 0.6f || model.Names[model.Bone[3 * i]] != lastBone)
                        continue;
                    sum += model.Position[i];
                    ++used;
                    reach = Math.Max(reach, (model.Position[i] - heads[2]).Dot(direction));
                }
                heads[3] = heads[2] + (sum * (1.0 / used) - heads[2]).Unit * reach;
                for (int i = 0; i < 3; ++i) ends[i] = joint["finger_" + fingerNames[digit] + "_" + i + "_" + s];
                string tip = "finger_" + fingerNames[digit] + "_" + s + "_end";
                ends[3] = joint.ContainsKey(tip) ? joint[tip] : ends[2] + (ends[2] - ends[1]).Unit * ((heads[3] - heads[2]).Length * scale);
                for (int i = 0; i < 3; ++i)
                {
                    Vec a = heads[i + 1] - heads[i], b = ends[i + 1] - ends[i], along = b.Unit;
                    Finger finger = new Finger();
                    finger.Turned = RotationBetween(rotation.Rotate(a), b).Times(rotation);
                    double more = b.Length / a.Length - scale;
                    Mat stretch = Mat.Columns(along * (along.X * more) + new Vec(scale, 0, 0), along * (along.Y * more) + new Vec(0, scale, 0),
                        along * (along.Z * more) + new Vec(0, 0, scale), new Vec());
                    finger.Head = heads[i];
                    finger.End = ends[i];
                    finger.Matrix = stretch.Times(finger.Turned);
                    finger.Joint = "finger_" + fingerNames[digit] + "_" + i + "_" + s;
                    maps["Bip01_" + S + "_" + own[i]] = finger;
                }
            }

            // The palm is pulled softly to where the fingers start now
            Vec quarter = hand(source("Forearm") * 0.25 + sw * 0.75);
            Vec[] controls = new Vec[7], moves = new Vec[7];
            for (int digit = 0; digit < 5; ++digit)
            {
                controls[digit] = hand(source("Finger" + digit));
                moves[digit] = joint["finger_" + fingerNames[digit] + "_0_" + s] - controls[digit];
            }
            controls[5] = tw;
            controls[6] = quarter;
            Func<Vec, Vec> palm = p =>
            {
                Vec start = hand(p), move = new Vec();
                double sum = 0.0;
                for (int i = 0; i < controls.Length; ++i)
                {
                    Vec d = start - controls[i];
                    double weight = 1.0 / Math.Pow(d.Dot(d) + 1e-6, 1.5);
                    move += moves[i] * weight;
                    sum += weight;
                }
                return start + move * (1.0 / sum);
            };

            Vec elbow = hand(source("Forearm")), shoulder = hand(source("UpperArm"));
            Vec hinge = (elbow - tw).Cross(shoulder - elbow).Unit;
            int first = order.Count;
            for (int i = 0; i < Lower; ++i)
            {
                order.Add("arm_lower_" + i);
                inverse["arm_lower_" + i] = Frame(tw, elbow - tw, ti - tp).Inverse();
            }
            order.Add("arm_upper");
            inverse["arm_upper"] = Frame(elbow, shoulder - elbow, hinge).Inverse();

            int[] renamed = new int[model.Count];
            bool[] isUsed = new bool[model.Count];
            List<int> faces = new List<int>();
            for (int i = 0; i < model.Indices.Length; i += 3)
            {
                bool isMine = true;
                for (int k = 0; k < 3; ++k) isMine = isMine && model.Names[model.Bone[3 * model.Indices[i + k]]].Contains("_" + S + "_");
                for (int k = 0; k < 3 && isMine; ++k) { faces.Add(model.Indices[i + k]); isUsed[model.Indices[i + k]] = true; }
            }
            List<int> keep = new List<int>();
            double u0 = double.MaxValue, v0 = double.MaxValue, u1 = double.MinValue, v1 = double.MinValue;
            for (int i = 0; i < model.Count; ++i)
            {
                if (!isUsed[i]) continue;
                renamed[i] = keep.Count;
                keep.Add(i);
                u0 = Math.Min(u0, model.U[i]); u1 = Math.Max(u1, model.U[i]);
                v0 = Math.Min(v0, model.V[i]); v1 = Math.Max(v1, model.V[i]);
            }
            // Only the part of the texture that shows the arm
            int size = model.Image.Width;
            Func<double, int> clip = x => (int)Math.Max(0, Math.Min(size, x));
            int x0 = clip(Math.Floor(u0 * size - 4)), y0 = clip(Math.Floor(v0 * size - 4)), x1 = clip(Math.Ceiling(u1 * size + 4)), y1 = clip(Math.Ceiling(v1 * size + 4));

            using (BinaryWriter w = new BinaryWriter(File.Create(target)))
            {
                w.Write(Encoding.ASCII.GetBytes("VRH1"));
                w.Write(keep.Count); w.Write(faces.Count); w.Write(order.Count); w.Write(ArmTexture);
                foreach (string name in order) { Bin.Name(w, name); inverse[name].Write(w); }
                Vec forearm = elbow - tw;
                foreach (int i in keep)
                {
                    double[] total = new double[order.Count];
                    Vec position = new Vec(), normal = new Vec(), rigid = hand(model.Position[i]);
                    double sum = 0.0;
                    for (int k = 0; k < Math.Min(3, model.NumBones[i]); ++k)
                    {
                        double weight = model.Weight[3 * i + k];
                        if (weight <= 0.0) continue;
                        string name = model.Names[model.Bone[3 * i + k]];
                        Vec moved = rigid;
                        Mat turned = rotation;
                        Finger finger;
                        if (maps.TryGetValue(name, out finger))
                        {
                            moved = finger.End + finger.Matrix.Rotate(model.Position[i] - finger.Head);
                            turned = finger.Turned;
                            total[order.IndexOf(finger.Joint)] += weight;
                        }
                        else if (name.Contains("UpperArm") || name.Contains("Clavicle"))
                            total[first + Lower] += weight;
                        else if (name.Contains("Forearm") || name.Contains("ulna"))
                        {
                            double where = Math.Max(0, Math.Min(1, (rigid - tw).Dot(forearm) / forearm.Dot(forearm))) * (Lower - 1);
                            int low = Math.Min((int)where, Lower - 2);
                            total[first + low] += weight * (1 - (where - low));
                            total[first + low + 1] += weight * (where - low);
                        }
                        else
                        {
                            moved = palm(model.Position[i]);
                            total[order.IndexOf(wrist)] += weight;
                        }
                        position += moved * weight;
                        normal += turned.Rotate(model.Normal[i]) * weight;
                        sum += weight;
                    }
                    position = position * (1.0 / sum);
                    normal = normal * (1.0 / Math.Max(normal.Length, 1e-6));
                    int[] top = new int[4];
                    double[] best = new double[4];
                    double all = 0.0;
                    for (int k = 0; k < 4; ++k)
                    {
                        for (int j = 1; j < total.Length; ++j)
                            if (total[j] > total[top[k]]) top[k] = j;
                        best[k] = Math.Max(0.0, total[top[k]]);
                        total[top[k]] = -1.0;
                        all += best[k];
                    }
                    w.Write((float)position.X); w.Write((float)position.Y); w.Write((float)position.Z);
                    w.Write((float)normal.X); w.Write((float)normal.Y); w.Write((float)normal.Z);
                    w.Write((float)((model.U[i] * size - x0) / (x1 - x0))); w.Write((float)((model.V[i] * size - y0) / (y1 - y0)));
                    for (int k = 0; k < 4; ++k) w.Write((float)(best[k] / all));
                    for (int k = 0; k < 4; ++k) w.Write((byte)top[k]);
                }
                foreach (int i in faces) w.Write((ushort)renamed[i]);
                w.Write(model.Image.Resize(x0, y0, x1, y1, ArmTexture, ArmTexture).ToBytes(true));
            }
        }

        static float[] Blur(float[] source, int width, int height, double sigma)
        {
            int radius = (int)Math.Round(sigma * 4);
            float[] kernel = new float[2 * radius + 1];
            double sum = 0.0;
            for (int i = 0; i < kernel.Length; ++i) { double v = Math.Exp(-(i - radius) * (i - radius) / (2 * sigma * sigma)); kernel[i] = (float)v; sum += v; }
            Func<int, int, int> mirror = (i, n) =>
            {
                while (i < 0 || i >= n) i = i < 0 ? -i : 2 * n - 2 - i;
                return i;
            };
            float[] half = new float[source.Length], result = new float[source.Length];
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                    for (int k = 0; k < kernel.Length; ++k)
                        half[y * width + x] += source[y * width + mirror(x + k - radius, width)] * (float)(kernel[k] / sum);
            for (int y = 0; y < height; ++y)
                for (int k = 0; k < kernel.Length; ++k)
                {
                    int row = mirror(y + k - radius, height) * width;
                    for (int x = 0; x < width; ++x)
                        result[y * width + x] += half[row + x] * (float)(kernel[k] / sum);
                }
            return result;
        }

        // Scratched metal for the sights, from the dust cover of a rifle
        public static void BuildMetal(Pak pak, string target)
        {
            const int left = 150, up = 54, w = 336, h = 146, W = 1024, H = 256;
            Picture rifle = ReadTexture(pak.Read("materials/models/v_models/weapons/rifle/ak47.vtf"));
            if (rifle.Width != 1024 || rifle.Height != 1024)
                rifle = rifle.Resize(0, 0, rifle.Width, rifle.Height, 1024, 1024);
            float[] light = new float[w * h], shine = new float[w * h];
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    int at = ((y + up) * rifle.Width + x + left) * 4;
                    light[y * w + x] = (rifle.Data[at] + rifle.Data[at + 1] + rifle.Data[at + 2]) / 3 + 4;
                    shine[y * w + x] = rifle.Data[at + 3];
                }
            float[] lightMean = Blur(light, w, h, 26), shineMean = Blur(shine, w, h, 30);
            // Mirrored, so that it repeats without a seam
            Picture tile = new Picture(2 * w, 2 * h);
            for (int y = 0; y < 2 * h; ++y)
                for (int x = 0; x < 2 * w; ++x)
                {
                    int from = (y < h ? y : 2 * h - 1 - y) * w + (x < w ? x : 2 * w - 1 - x), to = (y * 2 * w + x) * 4;
                    tile.Data[to] = Math.Min(1, light[from] / Math.Max(lightMean[from], 1) * 0.5f);
                    tile.Data[to + 1] = Math.Max(0, Math.Min(255, shine[from] - shineMean[from] * 0.8f));
                }
            Picture wide = tile.Resize(0, 0, 2 * w, 2 * h, W, H), turned = new Picture(H, W);
            for (int y = 0; y < W; ++y)
                for (int x = 0; x < H; ++x)
                    turned.Data[(y * H + x) * 4] = wide.Data[(x * W + W - 1 - y) * 4];
            turned = turned.Resize(0, 0, H, W, W, H);
            byte[] pixels = new byte[W * H * 4];
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                {
                    float second = turned.Data[(((y - 70 + H) % H) * W + (x - 300 + W) % W) * 4], first = wide.Data[(y * W + x) * 4];
                    int at = (y * W + x) * 4;
                    pixels[at] = pixels[at + 1] = pixels[at + 2] = (byte)(Math.Max(0, Math.Min(1, first * 0.75f + second * 0.25f)) * 255);
                    pixels[at + 3] = (byte)(Math.Max(0, Math.Min(1, wide.Data[at + 1] / 150)) * 255);
                }
            using (BinaryWriter file = new BinaryWriter(File.Create(target)))
            {
                file.Write(Encoding.ASCII.GetBytes("VRT1"));
                file.Write(W); file.Write(H); file.Write(pixels);
            }
        }

        // Returns what didn't work, or nothing
        public static string[] Build(string game, string gloves)
        {
            List<string> problems = new List<string>();
            string folder = Path.Combine(Path.Combine(game, "VR"), "hands");
            Directory.CreateDirectory(folder);
            foreach (string side in new[] { "left", "right" })
                BuildGlove(Path.Combine(gloves, "vr_glove_" + side + "_model.glb"), Path.Combine(folder, side + ".vrhand"));
            Console.WriteLine("  gloves");
            Pak pak = new Pak(game);
            try { BuildMetal(pak, Path.Combine(Path.Combine(game, "VR"), "sight_metal.vrtex")); Console.WriteLine("  metal"); }
            catch (Exception error) { problems.Add("metal: " + error.Message); }
            foreach (string survivor in Survivors)
                try
                {
                    Model model = ReadModel(pak, "models/weapons/arms/v_arms_" + survivor);
                    foreach (string side in new[] { "left", "right" })
                        BuildArm(model, side, Path.Combine(folder, side + ".vrhand"), Path.Combine(folder, "arms_" + survivor + "_" + side + ".vrhand"));
                    Console.WriteLine("  " + survivor);
                }
                catch (Exception error) { problems.Add(survivor + ": " + error.Message); }
            return problems.ToArray();
        }
    }
}
