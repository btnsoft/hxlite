import haxe.ds.Vector;
class Main { static function main() {
 var v = new Vector<Int>(3); v[7] = 1; trace(v.length); v.fill(4); trace(v.toArray(), v.join("|"));
 var c = v.copy(); c[3] = 9; c[0] = 1; trace(c.length, c.toArray(), v[0]); var m = v.map(x -> x + "!"); m[5] = "z"; trace(m.length, m.toArray());
 var f = Vector.fromArrayCopy([1, 2]); f[2] = 3; trace(f.length, new Vector<Int>(2, 9).toArray(), Vector.fromData(f.toData()).length);
 Vector.blit(f, 0, f, 1, 1); trace(f.toArray(), f == f.copy(), [for (x in f) x]);
} }
