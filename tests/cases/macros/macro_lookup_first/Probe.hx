import haxe.macro.Context;

class Probe {
    static var visits = 0;

    public static macro function record() {
        visits++;
        return macro 42;
    }

    public static macro function inspect() {
        var pos = Context.currentPos();
        Context.onGenerate(function(_) {
            if (visits != 1) Context.error("Unexpected initializer count " + visits, pos);
        });
        var typeResult = try {
            Context.getType("subject");
            "found";
        } catch (e:Dynamic) Std.string(e);
        var moduleResult = try {
            Context.getModule("subject");
            "found";
        } catch (e:haxe.macro.Expr.Error) e.message;
        Context.getType("Subject");
        return macro $v{typeResult + "\n" + moduleResult};
    }
}
