import haxe.macro.Context;
class Main {
    macro static function inspect(e) {
        try {
            throw Context.typeof(e);
        } catch (t:Dynamic) {
            var s = Std.string(t);
            return macro $v{s};
        }
    }
    static function main() {
        Sys.println(inspect(1));
        Sys.println(inspect("ok"));
    }
}
