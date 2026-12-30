import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

class Factory {
    public static function asType(name:String):Type {
        Sys.println([Context.getLocalModule(), Std.string(Context.getLocalType())]);
        return Context.getType(name);
    }

    public static function record():ComplexType return macro:{id:Int, label:String};
}
