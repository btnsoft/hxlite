import haxe.macro.Context;
import haxe.macro.Expr;

class Main {
    static macro function make():Expr {
        var p = Context.currentPos();
        var t = macro class Generated {
            public static function run() return "value".tagged();
        };
        Context.defineModule("Generated", [t], [], [{pack:["kit"], name:"Tools", sub:"Text"}]);
        return macro Generated.run();
    }

    static function main() {
        Sys.println(make());
    }
}
