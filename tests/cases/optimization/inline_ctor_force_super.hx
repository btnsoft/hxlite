class Parent {
    public function new() {}
}
class Child extends Parent {
    public function new() {
        super();
    }
}
class Main {
    static function main() {
        var child = inline new Child();
    }
}
