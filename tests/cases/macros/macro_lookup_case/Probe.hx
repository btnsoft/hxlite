import haxe.macro.Context;

class Probe {
    static var calls = 0;

    public static macro function inspect() {
        calls++;
        var pos = Context.currentPos();
        Context.onGenerate(function(_) {
            if (calls != 1) Context.error("Unexpected call count " + calls, pos);
        });
        var typeResult = try {
            Context.getType("main");
            "found";
        } catch (e:Dynamic) Std.string(e);
        var moduleResult = try {
            Context.getModule("MaiN");
            "found";
        } catch (e:haxe.macro.Expr.Error) e.message;
        return macro $v{typeResult + "\n" + moduleResult};
    }
}
