import haxe.macro.Context;

class Probe {
    public static macro function inspect(name:String) {
        var result = try {
            Context.getType(name);
            "found";
        } catch (e:haxe.macro.Expr.Error) e.message
          catch (e:Dynamic) Std.string(e);
        return macro $v{result};
    }
}
