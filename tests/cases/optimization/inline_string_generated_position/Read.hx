import haxe.macro.Context;
class Read {
    public static macro function value():haxe.macro.Expr {
        var p = Context.currentPos();
        return Context.parseInlineString("'hi ${who}'", p);
    }
}
