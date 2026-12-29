import haxe.macro.Context;

class Main {
    static macro function inspect() {
        try Context.getModule("data.subject") catch (e:haxe.macro.Expr.Error) Context.error(e.message, Context.currentPos());
        return macro 1;
    }

    static function main() inspect();
}
