/* The names a serialized value carries are those of the reference, so either side reads the other. */
enum E { A; B(x:Int); }
class Main { static function main() {
 var m = new haxe.ds.EnumValueMap<E, Int>(); m.set(A, 1); m.set(B(2), 3); trace(haxe.Serializer.run(m)); trace(haxe.Json.stringify(m)); trace(haxe.Serializer.run(haxe.Int64.make(1, 2)));
 var r:haxe.ds.EnumValueMap<E, Int> = haxe.Unserializer.run(haxe.Serializer.run(m)); trace(r.get(B(2)), r.toString());
 var q:haxe.Int64 = haxe.Unserializer.run("cy20:haxe._Int64.___Int64y4:highi1y3:lowi2g"); trace(haxe.Int64.toStr(q));
} }
