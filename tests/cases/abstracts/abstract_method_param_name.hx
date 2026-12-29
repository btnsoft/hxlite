abstract class Base {
    abstract public function keep<T>(value:T):T;
}
class Concrete extends Base {
    public function keep<U>(value:U):U return value;
}
class Main { static function main() Sys.println("unexpected"); }
