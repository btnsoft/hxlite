enum Token { Stop; Word(n:Int, ?text:String); }
class Main {
    static function main() {
        var en:Dynamic = Token;
        var f = en.Word;
        Sys.println(en.Word(1));
        Sys.println(f(2, "name"));
        Sys.println(Reflect.isFunction(f));
        Sys.println(Reflect.field(Token, "Word")(3));
        Sys.println(en.Stop);
    }
}
