import haxe.macro.Context;
import haxe.macro.Expr;
class M {
    public static function run():Array<Field> {
        var out:Array<String> = [];
        var fields = Context.getBuildFields();
        out.push(Std.string(fields[0].name));
        if (out.join("\n") != "_new") Context.error(out.join("\n"), Context.currentPos());
        return null;
    }
}
