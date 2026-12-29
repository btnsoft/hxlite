import haxe.macro.Context;
import haxe.macro.Expr;
class M {
    public static function run():Array<Field> {
        var fields = Context.getBuildFields();
        for (f in fields) if (f.name == "_new") switch f.kind {
            case FFun(fn):
                switch fn.expr.expr {
                    case EBlock(body):
                        body.insert(body.length - 1, macro this = this * 2);
                    case _:
                }
            case _:
        }
        return fields;
    }
}
