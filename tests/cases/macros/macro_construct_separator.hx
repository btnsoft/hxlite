class Main {
    static macro function n():haxe.macro.Expr
        return {expr:EConst(CInt("1_50")),pos:haxe.macro.Context.currentPos()};
    static function main() Sys.println(n());
}
