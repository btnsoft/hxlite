enum E { P; Q(i:Int, ?name:String); }
class Main {
    static function main() {
        var v = Type.createEnum(E, "Q", [1, "extra", 42]);
        Sys.println(Type.enumParameters(v));
        Sys.println(Type.createEnumIndex(E, 1, []));
        try Sys.println(Type.createEnum(E, "P", [1])) catch (e:haxe.Exception) Sys.println(e.message);
        try Sys.println(haxe.Unserializer.run("wy1:Ey1:Q:0")) catch (e:haxe.Exception) Sys.println(e.message);
        Sys.println(haxe.Unserializer.run("wy1:Ey1:P:0"));
    }
}
