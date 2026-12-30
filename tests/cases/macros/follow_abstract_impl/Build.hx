import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.TypeTools;

class Build {
    public static function inspect():Array<Field> {
        var t = Context.getLocalType();
        for (v in [t, Context.follow(t), Context.follow(t, true), Context.followWithAbstracts(t), Context.followWithAbstracts(t, true)]) {
            switch v {
                case TInst(c, _): Sys.println(c.get().name);
                default: Sys.println("lost class");
            }
        }
        Sys.println(TypeTools.getClass(t).name);
        return Context.getBuildFields();
    }
}
