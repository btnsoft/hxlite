import haxe.macro.Context;
class Main {
    macro static function inspect() {
        throw Context.getLocalClass();
    }
    static function main() inspect();
}
