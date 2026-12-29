extern class Other {
    public static inline function main():Void Sys.println("direct");
}
function main() {
    Other.main();
    Sys.println(Reflect.hasField(Other, "main"));
    Sys.println(Type.getClassFields(Other));
}
class Main {
    static extern inline function main():Void Sys.println("hidden");
}
