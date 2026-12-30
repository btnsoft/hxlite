import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.TypeTools;

typedef Label<Const> = String;

class Main {
    static macro function describe(e:Expr) {
        return switch Context.typeof(e) {
            case TType(_, [p = TInst(c, _)]):
                var text = [c.toString(), c.get().name, Std.string(p), TypeTools.toString(p)].join(" ");
                macro $v{text};
            default: macro "unexpected type";
        }
    }

    static function main() {
        Sys.println(describe((null:Label<255>)));
        Sys.println(describe((null:Label<0xF>)));
        Sys.println(describe((null:Label<1.25>)));
        Sys.println(describe((null:Label<"red">)));
        Sys.println(describe((null:Label<true>)));
    }
}
