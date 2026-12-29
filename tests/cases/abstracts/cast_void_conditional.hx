class Main {
    static function op():Void {}
    static function main() {
        var x:Int = if (true) cast op() else 1;
    }
}
