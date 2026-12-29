import haxe.macro.Context;
import haxe.macro.Expr;

class Main {
    static macro function make():Expr {
        var p = Context.currentPos();
        var t = macro class Generated {
            public static function run() return new Token().value();
        };
        Context.defineModule("Generated", [t], [{path: [{name:"Palette", pos:p}], mode:INormal}], []);
        return macro Generated.run();
    }

    static function main() {
        Sys.println(make());
        var hidden = new Token();
    }
}
