abstract Size<T=Size>(Int) from Int {}
interface Marker<T=Marker> {}
typedef Box<T=Box> = { n:Int };
enum Flag<T=Flag> { On; }
class Main {
    static function main() {
        var n:Size = 7;
        var box:Box = { n: 3 };
        Sys.println(n);
        Sys.println(box.n);
        Sys.println(On);
    }
}
