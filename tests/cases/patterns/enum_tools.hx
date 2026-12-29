enum F { A; B(x:Int); } enum G<T> { C; D(x:T); }
class Main { static function main() { trace(F.createByName("A")); trace(F.getConstructors()); trace(haxe.EnumTools.createByName(G, "C")); trace(G.getName()); trace(G.createAll()); } }
