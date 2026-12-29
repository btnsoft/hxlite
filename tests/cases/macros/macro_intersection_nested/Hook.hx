class Hook {
    public static macro function build():Array<haxe.macro.Expr.Field>
        return haxe.macro.Context.getBuildFields();
}
