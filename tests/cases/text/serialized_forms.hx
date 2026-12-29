import haxe.Serializer; import haxe.Unserializer;
enum E4 { A; B(i:Int, s:String); C(e:E4); }
class P4 { public var x:Int = 1; var d:Date; public function new() { d = Date.fromTime(0); } }
class Q4 { var v = 3; public function new() {} @:keep function hxSerialize(s:Serializer) { s.serialize("custom"); s.serialize(v); } @:keep function hxUnserialize(u:Unserializer) { trace(u.unserialize()); v = (u.unserialize() : Int) * 2; } public function get() return v; }
class Main { static function t(v:Dynamic):Dynamic { var s = Serializer.run(v); trace(s); var u:Dynamic = Unserializer.run(s); trace(Serializer.run(u) == s); return u; } static function main() {
 t(null); t(true); t(0); t(-15); t(1.5); t(Math.NaN); t(Math.NEGATIVE_INFINITY); t("héllo wörld %"); t([1, null, null, null, 4, null]); t({a: 1, b: "x", c: "x"}); t(A); t(B(3, "q")); t(C(C(A)));
 trace((t(new P4()):P4).x); trace((t(new Q4()):Q4).get()); t(["a" => 1, "b" => 2]); t([3 => "x"]); var l = new List(); l.add("y"); l.add("z"); t(l); t(haxe.io.Bytes.ofString("bytes!")); t(P4); t(E4);
 var o = {k: null}; var m = new haxe.ds.ObjectMap(); m.set(o, 5); t(m).keys().hasNext(); Serializer.USE_CACHE = true; var sh = {n: 1}; t([sh, sh]); Serializer.USE_CACHE = false; Serializer.USE_ENUM_INDEX = true; t(B(1, null)); Serializer.USE_ENUM_INDEX = false;
 for (bad in ["zq", "cy4:Nopeg", "a", "", "y3:ab", "i", "wy2:E4y1:Zg:0", "oy1:a", "r5"]) try trace(Unserializer.run(bad)) catch (e:Dynamic) trace(bad, Std.string(e)); try t(function() {}) catch (e:Dynamic) trace(Std.string(e)); 
 var s = new Serializer(); s.serialize(1); s.serialize("a"); s.serializeException("ex"); trace(s.toString()); var u = new Unserializer(s.toString()); trace(u.unserialize(), u.unserialize()); try u.unserialize() catch (e:Dynamic) trace("thrown", Std.string(e)); } }
