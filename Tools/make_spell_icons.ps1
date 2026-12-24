# Draws the spell panel's icons (dark ink on nothing, 128 x 128) as T_Spell_<row name>.png, plus Sheet.png to look at them all.
#   & Tools\make_spell_icons.ps1 [-Out <folder>]      then load them with Tools/import_spell_icons.py
param([string]$Out = (Join-Path (Split-Path $PSScriptRoot) "Saved\SpellIcons"))
New-Item -ItemType Directory -Force $Out | Out-Null
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging;
public static class SpellIcons
{
	static Graphics G;
	static readonly Color InkColor = Color.FromArgb(255, 52, 28, 62);
	static Brush Ink = new SolidBrush(InkColor);
	static PointF[] P(params double[] v) { var r = new PointF[v.Length / 2]; for (int i = 0; i < r.Length; i++) r[i] = new PointF((float)v[2 * i], (float)v[2 * i + 1]); return r; }
	static void Dot(double x, double y, double r) { G.FillEllipse(Ink, (float)(x - r), (float)(y - r), (float)(2 * r), (float)(2 * r)); }
	static void Poly(params double[] v) { G.FillPolygon(Ink, P(v)); }
	static void Blob(double tension, params double[] v) { G.FillClosedCurve(Ink, P(v), FillMode.Winding, (float)tension); }
	// A brush stroke through the points, its width going from a over m in the middle to b.
	static void Stroke(double a, double m, double b, params double[] v)
	{
		var p = P(v); int n = p.Length - 1;
		for (int i = 0; i < n; i++)
		{
			PointF p0 = p[Math.Max(i - 1, 0)], p1 = p[i], p2 = p[i + 1], p3 = p[Math.Min(i + 2, n)];
			for (int k = 0; k <= 60; k++)
			{
				double t = k / 60.0, u = (i + t) / n, t2 = t * t, t3 = t2 * t;
				Func<double, double, double, double, double> C = (q0, q1, q2, q3) => 0.5 * (2 * q1 + (q2 - q0) * t + (2 * q0 - 5 * q1 + 4 * q2 - q3) * t2 + (3 * q1 - q0 - 3 * q2 + q3) * t3);
				Dot(C(p0.X, p1.X, p2.X, p3.X), C(p0.Y, p1.Y, p2.Y, p3.Y), 0.5 * (u < 0.5 ? a + (m - a) * 2 * u : m + (b - m) * (2 * u - 1)));
			}
		}
	}
	static void Line(double w, double x0, double y0, double x1, double y1) { Stroke(w, w, w, x0, y0, x1, y1); }
	static void Arrow(double x, double y0, double y1) // shaft from y0, tip at y1
	{
		double d = Math.Sign(y1 - y0);
		Stroke(9, 6, 7, x + 1, y0, x, y1 - 10 * d);
		Poly(x, y1, x - 12, y1 - 16 * d, x, y1 - 11 * d, x + 12, y1 - 16 * d);
	}
	static void Erase(Action a) { var ink = Ink; Ink = new SolidBrush(Color.Transparent); G.CompositingMode = CompositingMode.SourceCopy; a(); G.CompositingMode = CompositingMode.SourceOver; Ink = ink; }
	static void Person(double x, double y, double s) { Dot(x, y - 24 * s, 8 * s); Poly(x - 11 * s, y - 14 * s, x + 11 * s, y - 14 * s, x + 7 * s, y + 8 * s, x + 9 * s, y + 32 * s, x + 2 * s, y + 32 * s, x, y + 12 * s, x - 2 * s, y + 32 * s, x - 9 * s, y + 32 * s, x - 7 * s, y + 8 * s); }

	static void Draw(string n)
	{
		switch (n)
		{
		case "Blast":
			Blob(0.45, 50, 92, 24, 84, 12, 62, 20, 36, 27, 50, 34, 44, 36, 26, 52, 6, 53, 26, 64, 40, 70, 34, 72, 22, 84, 42, 88, 64, 76, 84);
			Erase(() => Blob(0.5, 50, 84, 40, 76, 43, 62, 51, 50, 55, 62, 61, 72, 58, 80));
			break;
		case "Convert":
			Stroke(8, 7, 8, 12, 13, 50, 11, 88, 13); Stroke(8, 7, 8, 88, 13, 90, 50, 88, 88); Stroke(8, 7, 8, 88, 88, 50, 90, 12, 88); Stroke(8, 7, 8, 12, 88, 10, 50, 12, 13);
			Poly(50, 17, 83, 82, 17, 82); Erase(() => Dot(50, 60, 13)); Dot(50, 60, 5);
			break;
		case "Swarm": // a wasp, stinger down
			Blob(0.5, 48, 34, 66, 32, 82, 44, 87, 62, 78, 80, 60, 94, 68, 76, 66, 60, 56, 50, 46, 46);
			Dot(38, 40, 12); Blob(0.5, 28, 36, 20, 44, 8, 58, 16, 60, 30, 52);
			Stroke(3, 8, 4, 44, 32, 46, 16, 64, 6); Stroke(3, 7, 3, 36, 30, 32, 18, 40, 6);
			Stroke(4, 3, 2, 34, 50, 32, 60, 26, 68); Stroke(4, 3, 2, 42, 50, 42, 62, 37, 72); Stroke(4, 3, 2, 50, 50, 52, 62, 48, 74); Stroke(3, 2, 2, 18, 46, 10, 40, 5, 42);
			Erase(() => { Stroke(2, 4, 2, 62, 32, 60, 42, 57, 50); Stroke(2, 4, 2, 80, 42, 74, 50, 66, 58); Stroke(2, 4, 2, 87, 62, 78, 66, 68, 70); });
			break;
		case "Invisibility":
			Stroke(4, 9, 5, 6, 66, 24, 38, 54, 25, 80, 36, 94, 52); Stroke(4, 8, 5, 14, 58, 36, 74, 62, 72, 94, 52);
			Stroke(6, 6, 6, 50, 32, 66, 40, 66, 58, 52, 67, 38, 58, 38, 41, 50, 32); Dot(52, 50, 8);
			Stroke(2, 5, 2, 72, 36, 80, 48, 74, 64);
			break;
		case "MagicalShield": // a raised fist
			Blob(0.35, 16, 40, 22, 30, 32, 30, 34, 40, 34, 58, 16, 58); Blob(0.35, 33, 22, 40, 14, 49, 17, 51, 28, 51, 56, 33, 56);
			Blob(0.35, 50, 18, 57, 11, 66, 15, 68, 26, 68, 56, 50, 56); Blob(0.35, 67, 24, 74, 17, 83, 23, 84, 34, 83, 56, 67, 56);
			Blob(0.3, 14, 50, 84, 50, 88, 62, 80, 78, 74, 92, 28, 92, 22, 78, 14, 66);
			Erase(() => { Stroke(3, 3, 2, 33, 26, 33.5, 40, 33, 54); Stroke(3, 3, 2, 50, 20, 50.5, 36, 50, 54); Stroke(3, 3, 2, 67, 22, 67.5, 38, 67, 54); Stroke(2, 5, 2, 20, 58, 40, 56, 60, 62, 70, 74); });
			break;
		case "LandBridge": Stroke(9, 8, 9, 6, 56, 28, 48, 50, 28, 72, 48, 94, 56); Arrow(50, 92, 48); break;
		case "Erode": Stroke(9, 8, 9, 6, 48, 28, 56, 50, 78, 72, 56, 94, 48); Arrow(50, 10, 58); break;
		case "Flatten": Stroke(8, 9, 8, 8, 51, 50, 49, 92, 50); Arrow(50, 6, 42); Arrow(50, 94, 58); break;
		case "Lightning": Poly(54, 4, 84, 7, 62, 36, 82, 34, 52, 62, 66, 61, 30, 97, 40, 68, 26, 70, 42, 45, 22, 47); break;
		case "Hypnotize":
			{ var v = new List<double>(); for (int i = 0; i <= 44; i++) { double a = i * 0.41 + 2.2, r = 3 + i * 0.92; v.Add(50 + r * Math.Cos(a)); v.Add(50 + r * Math.Sin(a)); } Stroke(9, 7, 4, v.ToArray()); }
			break;
		case "Tornado":
			Stroke(10, 17, 9, 12, 38, 26, 20, 56, 13, 88, 20); Stroke(7, 14, 8, 26, 58, 38, 44, 58, 38, 80, 42);
			Stroke(6, 11, 6, 38, 74, 46, 64, 58, 59, 70, 62); Stroke(9, 6, 1, 56, 76, 50, 84, 38, 95);
			break;
		case "Swamp": // reeds going under
			Blob(0.5, 18, 14, 27, 12, 33, 24, 34, 38, 26, 40, 20, 28); Stroke(4, 4, 7, 30, 36, 36, 58, 42, 78); Blob(0.5, 76, 6, 85, 9, 83, 24, 77, 36, 69, 33, 71, 18); Stroke(4, 4, 7, 73, 32, 68, 46, 64, 58);
			Stroke(1, 6, 7, 8, 62, 22, 68, 40, 82); Stroke(7, 6, 1, 40, 82, 50, 68, 54, 56); Stroke(1, 5, 7, 44, 32, 52, 44, 63, 60); Stroke(7, 5, 1, 63, 60, 76, 52, 92, 50);
			Stroke(1, 6, 1, 14, 90, 40, 86, 70, 92); Stroke(1, 5, 1, 52, 70, 68, 68, 86, 72);
			break;
		case "Fissure": Poly(56, 4, 48, 16, 74, 18, 48, 34, 82, 40, 44, 56, 80, 66, 48, 76, 76, 97, 22, 78, 50, 66, 14, 58, 52, 42, 20, 36, 46, 22, 26, 18); break;
		case "Firestorm":
			foreach (var m in new[] { new[] { 34.0, 34.0, 1.0 }, new[] { 70.0, 48.0, 1.0 }, new[] { 24.0, 78.0, 1.0 } })
			{
				double x = m[0], y = m[1];
				Dot(x, y, 11); Poly(x - 9, y - 7, x + 30, y - 30, x + 14, y - 10, x + 27, y - 12, x + 9, y + 7);
				Erase(() => Stroke(1, 3, 1, x + 2, y - 1, x + 12, y - 9, x + 22, y - 19));
			}
			break;
		case "AngelOfDeath":
			Dot(50, 17, 7); Blob(0.3, 42, 26, 58, 26, 55, 44, 57, 58, 43, 58, 45, 44);
			Stroke(9, 6, 5, 47, 54, 41, 74, 34, 93); Stroke(9, 6, 5, 53, 54, 59, 74, 66, 93); Stroke(5, 4, 2, 34, 93, 28, 94, 24, 92); Stroke(5, 4, 2, 66, 93, 72, 94, 76, 92);
			foreach (int s in new[] { -1, 1 }) Poly(50 + s * 5, 27, 50 + s * 17, 22, 50 + s * 24, 8, 50 + s * 38, 20, 50 + s * 44, 42, 50 + s * 43, 66, 50 + s * 36, 50, 50 + s * 31, 64, 50 + s * 25, 46, 50 + s * 19, 58, 50 + s * 15, 42, 50 + s * 6, 44);
			break;
		case "Volcano":
			Blob(0.25, 38, 18, 50, 12, 64, 17, 74, 44, 95, 82, 78, 90, 50, 88, 24, 91, 5, 82, 24, 48);
			Erase(() => { Stroke(3, 7, 4, 46, 13, 38, 34, 44, 48, 34, 66, 38, 92); Stroke(4, 3, 1, 43, 48, 54, 58, 58, 74); });
			break;
		case "GhostArmy": // one real, two you can see through
			Person(20, 48, 0.95); Person(80, 48, 0.95); Erase(() => { for (int y = 20; y < 84; y += 9) { Line(3.5, 2, y, 36, y); Line(3.5, 64, y, 98, y); } });
			Erase(() => Person(50, 52, 1.5)); Person(50, 52, 1.3);
			break;
		case "Armageddon": // crossed blades
			foreach (int s in new[] { -1, 1 })
			{
				Action<double> blade = g => Poly(50 - s * 43, 7 - g, 50 - s * (30 - g), 11 - g, 50 + s * (26 + g), 65 - g, 50 + s * (17 - g), 74 + g, 50 - s * (39 + g), 20 + g);
				if (s == 1) Erase(() => blade(4));
				blade(0); Stroke(5, 8, 5, 50 + s * 33, 57, 50 + s * 22, 70, 50 + s * 9, 81); Stroke(8, 7, 7, 50 + s * 22, 70, 50 + s * 34, 82); Dot(50 + s * 38, 87, 6);
			}
			break;
		case "Teleport": // here and there
			Person(50, 50, 0.95);
			Stroke(2, 8, 7, 38, 90, 14, 74, 12, 40, 32, 14); Poly(48, 8, 27, 5, 37, 25); Stroke(2, 8, 7, 62, 10, 86, 26, 88, 60, 68, 86); Poly(52, 92, 73, 95, 63, 75);
			break;
		case "Bloodlust": // three claw marks and a drop
			Stroke(2, 11, 1, 34, 5, 24, 36, 8, 64); Stroke(2, 12, 1, 60, 5, 48, 40, 28, 76); Stroke(2, 11, 1, 86, 8, 76, 32, 62, 52);
			Blob(0.5, 72, 54, 80, 70, 84, 82, 72, 94, 60, 82, 64, 70);
			break;
		}
	}
	public static void Make(string folder, string[] names, int columns)
	{
		const int N = 128, Cell = 140;
		using (var sheet = new Bitmap(Cell * columns, Cell * ((names.Length + columns - 1) / columns)))
		using (var sg = Graphics.FromImage(sheet))
		{
			sg.Clear(Color.FromArgb(240, 185, 85));
			for (int i = 0; i < names.Length; i++)
				using (var big = new Bitmap(4 * N, 4 * N, PixelFormat.Format32bppArgb)) using (var bmp = new Bitmap(N, N, PixelFormat.Format32bppArgb))
				{
					using (G = Graphics.FromImage(big)) { G.Clear(Color.FromArgb(0, InkColor)); G.ScaleTransform(4 * N / 100f, 4 * N / 100f); Draw(names[i]); }
					for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) // only coverage counts: the colour is ink everywhere, so edges have no fringe
					{
						int a = 0; for (int k = 0; k < 16; k++) a += big.GetPixel(4 * x + k % 4, 4 * y + k / 4).A;
						bmp.SetPixel(x, y, Color.FromArgb(a / 16, InkColor));
					}
					bmp.Save(System.IO.Path.Combine(folder, "T_Spell_" + names[i] + ".png"), ImageFormat.Png);
					sg.DrawImage(bmp, Cell * (i % columns) + 6, Cell * (i / columns) + 6, N, N);
				}
			sheet.Save(System.IO.Path.Combine(folder, "Sheet.png"), ImageFormat.Png);
		}
	}
}
'@
[SpellIcons]::Make($Out, @("AngelOfDeath", "Volcano", "Fissure", "Erode", "Firestorm", "Tornado", "Swamp", "Flatten", "LandBridge", "Lightning",
	"Hypnotize", "Swarm", "Invisibility", "MagicalShield", "GhostArmy", "Blast", "Convert", "Armageddon", "Teleport", "Bloodlust"), 5)
"Icons in $Out"
