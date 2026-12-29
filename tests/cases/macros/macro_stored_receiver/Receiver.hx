import haxe.macro.Expr;
class Receiver {
    public function new() {}
    public macro function inspect(receiver:Expr) {
        var desc = switch receiver.expr {
            case EMeta(m, e): m.name + "/" + Std.string(m.pos) + "/" + haxe.macro.ExprTools.toString(e);
            default: "missing";
        };
        return macro $v{desc};
    }
}
