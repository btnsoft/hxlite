import haxe.macro.Context;
import haxe.macro.Expr;

class Main {
    static macro function make():Expr {
        var p = Context.currentPos();
        var t = macro class Generated {
            public static function run() return label() + new Renamed().value();
        };
        Context.defineModule("Generated", [t], [
            {path: [{name:"Palette", pos:p}, {name:"Token", pos:p}], mode:IAsName("Renamed")},
            {path: [{name:"Palette", pos:p}], mode:IAll}
        ], []);
        return macro Generated.run();
    }

    static function main() {
        Sys.println(make());
    }
}
