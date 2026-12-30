enum abstract Kind<T>(String) {
    var Item;
    var Other;
}

class Main {
    static macro function typeName(e) {
        var t = haxe.macro.Context.typeExpr(e).t;
        return macro $v{haxe.macro.TypeTools.toString(t)};
    }

    static function main() {
        Sys.println(typeName(Item));
        Sys.println(typeName(Kind.Item));
        Sys.println(typeName((Item : Kind<Int>)));
        var x:Kind<Int> = Item;
        Sys.println(typeName(x.Other));
    }
}
