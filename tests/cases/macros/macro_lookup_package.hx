import haxe.macro.Context;

class Main {
    static macro function inspect(name:String) {
        var result = try {
            Context.getType(name);
            "found";
        } catch (e:haxe.macro.Expr.Error) e.message
          catch (e:Dynamic) Std.string(e);
        return macro $v{result};
    }

    static function main() {
        Sys.println(inspect("subject.Other"));
        Sys.println(inspect("subject."));
        Sys.println(inspect("Main.Missing"));
    }
}
