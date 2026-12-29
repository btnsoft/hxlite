import haxe.macro.Context;
import haxe.macro.Expr;

class Main {
    static macro function make():Expr {
        var p = Context.currentPos();
        var one = macro class Generated { public static function run() return 1; };
        var two = macro class Extra { public static function get() return new Token().answer(); };
        var imports = [{path: [{name:"Palette", pos:p}], mode:INormal}];
        Context.defineModule("Generated", [one]);
        Context.defineModule("Generated", [two], imports);
        return macro Generated.run() + Generated.Extra.get();
    }
    static function main() Sys.println(make());
}
