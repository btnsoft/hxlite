class Main {
    static macro function id(e:haxe.macro.Expr):haxe.macro.Expr return e;
    static function main() {
        Sys.println(id(1_23));
        Sys.println(id(0xF_F));
        Sys.println(id(4.5_6));
        Sys.println(id(1_2e2));
    }
}
