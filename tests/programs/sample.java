import java.util.*;
class Main{
 public static void main(String[] args){
   List<Integer> a = new ArrayList<Integer>();
   for(int i=8;i>=2;i--) a.add(i*i);
   Collections.sort(a);
   System.out.println("sorted "+a);
 }
}
