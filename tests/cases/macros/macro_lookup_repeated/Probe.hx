import haxe.macro.Context;

class Probe {
    static var calls = 0;

    public static macro function inspect(name:String) {
        calls++;
        var pos = Context.currentPos();
        Context.onGenerate(function(_) {
            if (calls != 2) Context.error("Unexpected call count " + calls, pos);
        });
        var result = try {
            Context.getType(name);
            "found";
        } catch (e:Dynamic) Std.string(e);
        return macro $v{calls + ":" + result};
    }
}
