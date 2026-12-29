import haxe.io.Bytes; import haxe.ds.*;
class Main {
 static var seed = 42; static function rnd(n:Int) { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return (seed >> 8) % n; }
 static function val(d:Int):Dynamic return switch rnd(d > 3 ? 6 : 10) { case 0: rnd(1000) - 500; case 1: (rnd(100000) - 50000) / 64; case 2: "s" + rnd(50) + ["é", "\"", "\n", "😀", "\\", ""][rnd(6)]; case 3: rnd(2) == 0; case 4: null; case 5: rnd(3) == 0 ? Math.pow(10, rnd(40) - 20) * (rnd(9) + 1) : 1.0 * rnd(5); case 6 | 7: [for (_ in 0...rnd(5)) val(d + 1)]; case _: var o:Dynamic = {}; for (_ in 0...rnd(5)) Reflect.setField(o, ["a", "b", "key", "x y", "é", "length"][rnd(6)], val(d + 1)); o; }
 static function main() {
  for (i in 0...150) { var v:Dynamic = val(0); var j = haxe.Json.stringify(v); Sys.println(j); Sys.println(haxe.Json.stringify(haxe.Json.parse(j)) == j); if (i % 5 == 0) Sys.println(haxe.Json.stringify(v, null, " ")); var s = haxe.Serializer.run(v); Sys.println(s); Sys.println(haxe.Json.stringify(haxe.Unserializer.run(s)) == j); Sys.println(Std.string(v)); }
  // broken input: every prefix and single byte change
  var j = '{"a":[1,2.5e3,"x\\u00e9\\n",null,true],"b":{"c":-0.1}}';
  for (i in 0...j.length) Sys.println(try haxe.Json.stringify(haxe.Json.parse(j.substr(0, i))) catch (e) e.message);
  for (i in 0...300) { var p = rnd(j.length); var k = j.substr(0, p) + "{}[],:\"0aeé-.\\ "  .charAt(rnd(15)) + j.substr(p + 1); Sys.println(try haxe.Json.stringify(haxe.Json.parse(k)) catch (e) e.message); }
  var m = new IntMap<Int>(), sm = new StringMap<Int>(), bt = new BalancedTree<Int, Int>(), l = new List<Int>(), a = [];
  for (i in 0...3000) { var k = rnd(200) - 50; switch rnd(5) { case 0, 1, 2: m.set(k, i); sm.set("" + k, i); bt.set(k, i); l.add(k); a.push(k); case 3: Sys.print(m.remove(k) + "" + sm.remove("" + k) + bt.remove(k) + l.remove(k) + a.remove(k)); case _: Sys.print(m.get(k) + "" + sm.get("" + k) + bt.exists(k) + l.first() + a.indexOf(k)); } if (i % 200 == 0) { Sys.println(m.toString()); Sys.println(sm.toString()); Sys.println(bt.toString()); Sys.println(l.toString()); a.sort(Reflect.compare); Sys.println(a); } }
  for (n in 0...60) { var b = Bytes.alloc(rnd(80)); for (i in 0...b.length) b.set(i, rnd(256)); Sys.println(b.toHex() + haxe.crypto.Md5.make(b).toHex() + haxe.crypto.Sha1.make(b).toHex() + haxe.crypto.Sha256.make(b).toHex() + haxe.crypto.Base64.encode(b) + haxe.crypto.Crc32.make(b) + haxe.crypto.Adler32.make(b) + haxe.Serializer.run(b)); Sys.println(b.length > 8 ? b.getDouble(1) + " " + b.getFloat(2) + " " + b.getInt32(3) + " " + b.getUInt16(4) + haxe.Int64.toStr(b.getInt64(0)) : ""); Sys.println(UnicodeString.validate(b, UTF8)); }
 } }
