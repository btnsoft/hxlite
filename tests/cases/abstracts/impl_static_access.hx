enum abstract Mode(String) {
    var On = "on";
    static public var DEFAULT:Mode = Mode_Impl_.On;
    public static function id(x:Int):Int return x;
}
class Main {
    static function main() {
        Sys.println(Mode.DEFAULT);
        Sys.println(Mode_Impl_.On);
        Sys.println(Mode_Impl_.id(42));
    }
}
