import haxe.macro.Context;

class Main {
    static macro function lookup() {
        try Context.getType("MAIN") catch (e:Dynamic) Context.error(Std.string(e), Context.currentPos());
        return macro 1;
    }

    static function main() lookup();
}
