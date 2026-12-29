import haxe.CallStack;
class Main {
    static function fail() throw "e";
    static inline function inner() throw "e";
    static inline function outer() inner();
    static inline function relay() fail();
    static function plain() inner();
    static function main() {
        try outer() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try relay() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try plain() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
    }
}
