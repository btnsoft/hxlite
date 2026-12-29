import haxe.CallStack;
class Main {
    static inline function at(index:Int, xs:Array<Int>) return xs[index];
    static inline function add(n:Null<Int>) return n + 2;
    static function main() {
        var xs:Array<Int> = null;
        var n:Null<Int> = null;
        try Sys.println(at(0,
            /* ölçü */ xs
        )) catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try Sys.println(add(
            n
        )) catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
    }
}
