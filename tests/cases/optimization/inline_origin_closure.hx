import haxe.CallStack;
class Main {
    static inline function method() return CallStack.callStack();
    static function normal() return CallStack.callStack();
    static function main() {
        var cb = method;
        Sys.println(method());
        Sys.println(cb());
        Sys.println(Reflect.callMethod(null, method, []));
        Sys.println(normal());
        Sys.println(inline normal());
    }
}
