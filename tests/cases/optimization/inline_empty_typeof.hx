import haxe.macro.Context;
import haxe.macro.Type;

class Queue<X> {
    var item:X;
    inline function drop(data:X):Void {}
    public function pass<Y>(convert:X->Y) (null:Queue<Y>).drop(convert(item));
}
class Inspect {
    public macro static function watch() {
        Context.onAfterTyping(types -> {
            for (t in types) switch t {
                case TClassDecl(_.get() => c) if (c.name == "Queue"):
                    for (field in c.fields.get()) if (field.name == "pass") {
                        switch field.expr().expr {
                            case TFunction({expr:{expr:TBlock([first,last])}}):
                                switch [first.expr,last.expr] {
                                    case [TVar(v,{expr:TCall({expr:TLocal(_), t:TFun([{t:TInst(src,_)}],TInst(dst,_))},_)}), TConst(TNull)]:
                                        if (v.name == "data" && src.toString() == "Queue.X" && dst.toString() == "pass.Y") return;
                                    case _:
                                }
                            case _:
                        }
                    }
                case _:
            }
            Context.error("Unexpected typed expression", Context.currentPos());
        });
        return macro null;
    }
}
class Main {
    static function main() {
        Inspect.watch();
        Sys.println(42);
    }
}
