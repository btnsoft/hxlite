class Main {
    static macro function twice(x:haxe.macro.Expr):haxe.macro.Expr {
        return macro ($x * 2);
    }
    static function main() {
        Sys.println(twice(9));
    }
}
