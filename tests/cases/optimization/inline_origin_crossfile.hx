import haxe.CallStack;
class Main {
    static function main() {
        var o = new Origin();
        try o.fast() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        try o.slow() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
        var d:Dynamic = o;
        try d.fast() catch (e:Dynamic) Sys.println(CallStack.exceptionStack().copy());
    }
}
