abstract class Base {
    abstract function finish():Void;
}
class Concrete extends Base {
    function finish<T>():Void {}
}
class Main { static function main() Sys.println("unexpected"); }
