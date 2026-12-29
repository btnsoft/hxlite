class Build {
    public static macro function build():Array<haxe.macro.Expr.Field> {
        haxe.macro.Context.typeof(macro new Box(3).first());
        return null;
    }
}
