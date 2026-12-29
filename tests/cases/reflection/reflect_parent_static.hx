class Parent {
    public static var value = 2;
    public static function show() return value;
}
class Child extends Parent {}
class Grandchild extends Child {}
class Main {
    static function main() {
        var c:Dynamic = Grandchild;
        Sys.println(Reflect.field(Grandchild,"value"));
        Sys.println(Reflect.getProperty(Grandchild,"value"));
        Sys.println(Reflect.hasField(Grandchild,"value"));
        Sys.println(Reflect.field(Grandchild,"show")());
        Reflect.setField(Grandchild, "value", 9);
        Sys.println(c.value);
        Sys.println(Parent.value);
    }
}
