import haxe.CallStack;
class Main {
    static function fail() throw "error";
    static inline function guarded() {
        try fail() catch (e:Dynamic) {
            Sys.println(CallStack.exceptionStack(true).copy());
            Sys.println(CallStack.exceptionStack().copy());
        }
    }
    static function main() guarded();
}
