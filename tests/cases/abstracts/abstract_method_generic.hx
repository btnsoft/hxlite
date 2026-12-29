abstract class Base<T> {
    public function new() {}
    abstract public function choose<U>(tag:T, value:U):U;
}
class Concrete extends Base<String> {
    public function choose<U>(key:String, item:U):U return item;
}
class Main {
    static function main() {
        var base:Base<String> = new Concrete();
        Sys.println(base.choose("number", 8));
        Sys.println(base.choose("text", "here"));
    }
}
