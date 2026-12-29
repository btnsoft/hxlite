import haxe.macro.Context;
import haxe.macro.Expr;
class M {
    public static function run():Array<Field> {
        var out:Array<String> = [];
        var fields = Context.getBuildFields();
        for (f in fields) {
            out.push(Std.string(f.name));
            out.push(Std.string(f.access));
            out.push(Std.string([for (m in f.meta) m.name]));
            switch f.kind {
                case FFun(fn):
                    out.push(Std.string([for (a in fn.args) a.name]));
                    if (fn.ret != null) out.push(Std.string(new haxe.macro.Printer().printComplexType(fn.ret)));
                    if (fn.expr != null) out.push(Std.string(new haxe.macro.Printer().printExpr(fn.expr)));
                case _:
            }
        }
        if (out.join("\n") != "_new\n[APublic,AInline]\n[:noCompletion]\n[x]\nAmount<T>\n{\n\tvar @:this this:Array<T>;\n\tthis = [x];\n\treturn cast this;\n}\nget\n[APublic]\n[]\n[]\nreturn this[0]") Context.error(out.join("\n"), Context.currentPos());
        return fields;
    }
}
