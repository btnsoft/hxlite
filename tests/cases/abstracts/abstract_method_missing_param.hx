abstract class Base {
    abstract function finish<T>():Void;
}
class Concrete extends Base {
    function finish():Void {}
}
class Main { static function main() Sys.println("unexpected"); }
