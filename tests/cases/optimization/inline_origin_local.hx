import haxe.CallStack;
class Main {
    static function main() {
        inline function direct() throw "x";
        function ordinary() throw "x";
        try direct() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try ordinary() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
    }
}
