extern abstract Slots(Array<Int>) from Array<Int> {
    @:arrayAccess function getAt(index:Int):Int;
    @:arrayAccess function setAt(index:Int, value:Int):Int;
}
class Main {
    static function main() {
        var a:Slots = [3, 4];
        Sys.println(a[1]);
        a[1] = 7;
        Sys.println(a[1]);
    }
}
