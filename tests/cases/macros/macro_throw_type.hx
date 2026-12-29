import haxe.macro.Context;
class Main {
    macro static function inspect(e) {
        throw Context.typeof(e);
    }
    static function main() inspect(1);
}
