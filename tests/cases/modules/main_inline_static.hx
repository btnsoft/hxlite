class Other {
    public static extern inline function main():Void Sys.println("direct");
    public static inline function visible():Void Sys.println("visible");
}
class Main {
    static inline function main():Void {
        Other.main();
        Other.visible();
        Sys.println(Reflect.hasField(Other, "main"));
        Sys.println(Reflect.hasField(Other, "visible"));
        Sys.println(Type.getClassFields(Other));
    }
}
