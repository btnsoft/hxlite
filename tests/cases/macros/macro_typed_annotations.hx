import haxe.macro.Context;
import haxe.macro.Expr;
class Main {
    static macro function check(e:Expr) {
        var t = Context.typeExpr(e);
        var ast = Context.getTypedExpr(t);
        var text = haxe.macro.ExprTools.toString(ast);
        var value = Context.storeTypedExpr(t);
        return macro [$v{text}, Std.string($value)];
    }
    static function main() {
        trace(check((1) + (2)));
        trace(check(@:mergeBlock { 7; }));
    }
}
