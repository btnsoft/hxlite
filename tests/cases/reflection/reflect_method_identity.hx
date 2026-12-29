class Main {
    static function main() {
        var a:Dynamic = [1];
        Sys.println(Reflect.compareMethods(a,a));
        Sys.println(Reflect.compareMethods(a,[1]));
        Sys.println(Reflect.compareMethods(1,1));
        Sys.println(Reflect.compareMethods(true,true));
        Sys.println(Reflect.compareMethods(null,null));
    }
}
