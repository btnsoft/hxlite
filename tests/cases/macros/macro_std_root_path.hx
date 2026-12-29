import haxe.macro.Context;
class Main {
    static macro function same() {
        var get = Context.getType;
        var box = Std.string(get("std.demo.Box")) == Std.string(get("demo.Box"));
        var tag = Std.string(get("std.demo.Box.Tag")) == Std.string(get("demo.Box.Tag"));
        return macro $v{box && tag};
    }
    static function main() Sys.println(same());
}
