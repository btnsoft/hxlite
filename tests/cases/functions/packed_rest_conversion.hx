class Main {
    macro static function sameConversion(a:haxe.macro.Expr, b:haxe.macro.Expr) {
        function argumentKind(e:haxe.macro.Expr) {
            return switch haxe.macro.Context.typeExpr(e).expr {
                case TCall(_, [arg]): Type.enumConstructor(arg.expr);
                case _: throw "Expected one typed argument";
            }
        }
        return macro $v{argumentKind(a) == argumentKind(b)};
    }

    static function count(...values:Int) return values.length;

    static function main() {
        Sys.println(sameConversion(count(1, 2), count(...[1, 2])));
        Sys.println(sameConversion(count(), count(...[])));
    }
}
