class Box {
    public var value(default, set):Dynamic;
    public function new() {}
    public function set_value(input = "empty") return value = input;
}
abstract Label(String) {
    public function new() this = "";
    public var value(never, set):Dynamic;
    public function set_value(?input = "none") return input;
}
class Main {
    macro static function signature(e) return macro $v{"" + haxe.macro.Context.typeof(e)};
    static function main() {
        var box = new Box();
        Sys.println(signature(box.set_value));
        Sys.println(box.set_value());
        Sys.println(box.set_value(17));
        var label = new Label();
        Sys.println(signature(label.set_value));
        Sys.println(label.set_value());
        Sys.println(label.set_value(false));
    }
}
