import haxe.CallStack;
class Main {
    static inline function twice(i:Null<Int>) return i << 1;
    static inline function first(xs:Array<Int>) return xs[0] + 1;
    static function main() {
        var n:Null<Int> = null;
        var xs:Array<Int> = null;
        try Sys.println(twice(n)) catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try Sys.println(first(xs)) catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
    }
}
