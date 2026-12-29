abstract Items<T>(Array<T>) from Array<T> to Array<T> {}
abstract Width(Float) from Int to Float {}
class Main {
    static function main() {
        var items:Items<Int> = [42];
        var array:Array<Int> = items;
        var n:Width = array[0];
        var value:Float = n;
        Sys.println(value);
    }
}
