; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

declare void @memrefCopy(i64, ptr, ptr)

declare i32 @fpga_matmul_tiled_auto_scheduled(i32, i32, i32, ptr, ptr, ptr, i32, i32, i32)

define void @cosmic_matrix_blaster__systolic_kernel(ptr %0, ptr %1, i64 %2, i64 %3, i64 %4, i64 %5, i64 %6, ptr %7, ptr %8, i64 %9, i64 %10, i64 %11, i64 %12, i64 %13, ptr %14, ptr %15, i64 %16, i64 %17, i64 %18, i64 %19, i64 %20) {
  %22 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %14, 0
  %23 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %22, ptr %15, 1
  %24 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %23, i64 %16, 2
  %25 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %24, i64 %17, 3, 0
  %26 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %25, i64 %19, 4, 0
  %27 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %26, i64 %18, 3, 1
  %28 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %27, i64 %20, 4, 1
  %29 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %7, 0
  %30 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %29, ptr %8, 1
  %31 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %30, i64 %9, 2
  %32 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %31, i64 %10, 3, 0
  %33 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %32, i64 %12, 4, 0
  %34 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %33, i64 %11, 3, 1
  %35 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %34, i64 %13, 4, 1
  %36 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %0, 0
  %37 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %36, ptr %1, 1
  %38 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %37, i64 %2, 2
  %39 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %38, i64 %3, 3, 0
  %40 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %39, i64 %5, 4, 0
  %41 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %40, i64 %4, 3, 1
  %42 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %41, i64 %6, 4, 1
  %43 = alloca float, i64 128, align 4
  %44 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } poison, ptr %43, 0
  %45 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %44, ptr %43, 1
  %46 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %45, i64 0, 2
  %47 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %46, i64 128, 3, 0
  %48 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %47, i64 1, 4, 0
  %49 = alloca float, i64 128, align 4
  %50 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } poison, ptr %49, 0
  %51 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %50, ptr %49, 1
  %52 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %51, i64 0, 2
  %53 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %52, i64 128, 3, 0
  %54 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %53, i64 1, 4, 0
  %55 = alloca float, i64 64, align 4
  %56 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } poison, ptr %55, 0
  %57 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %56, ptr %55, 1
  %58 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %57, i64 0, 2
  %59 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %58, i64 64, 3, 0
  %60 = insertvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %59, i64 1, 4, 0
  %61 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %62 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %63 = insertvalue { ptr, ptr, i64 } poison, ptr %61, 0
  %64 = insertvalue { ptr, ptr, i64 } %63, ptr %62, 1
  %65 = insertvalue { ptr, ptr, i64 } %64, i64 0, 2
  %66 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %67 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %68 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %69 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %70 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %71 = extractvalue { ptr, ptr, i64 } %65, 0
  %72 = extractvalue { ptr, ptr, i64 } %65, 1
  %73 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %71, 0
  %74 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %73, ptr %72, 1
  %75 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %74, i64 0, 2
  %76 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %75, i64 8, 3, 0
  %77 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %76, i64 16, 4, 0
  %78 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %77, i64 8, 3, 1
  %79 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %78, i64 1, 4, 1
  %80 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 0
  %81 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 1
  %82 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %80, 0
  %83 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %82, ptr %81, 1
  %84 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %83, i64 0, 2
  %85 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %84, i64 8, 3, 0
  %86 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %85, i64 8, 4, 0
  %87 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %86, i64 8, 3, 1
  %88 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %87, i64 1, 4, 1
  %89 = call ptr @llvm.stacksave.p0()
  %90 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %79, ptr %90, align 8
  %91 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %90, 1
  %92 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %88, ptr %92, align 8
  %93 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %92, 1
  %94 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %91, ptr %94, align 8
  %95 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %93, ptr %95, align 8
  call void @memrefCopy(i64 4, ptr %94, ptr %95)
  call void @llvm.stackrestore.p0(ptr %89)
  %96 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 1
  %97 = ptrtoint ptr %96 to i64
  %98 = inttoptr i64 %97 to ptr
  %99 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 0
  %100 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 1
  %101 = insertvalue { ptr, ptr, i64 } poison, ptr %99, 0
  %102 = insertvalue { ptr, ptr, i64 } %101, ptr %100, 1
  %103 = insertvalue { ptr, ptr, i64 } %102, i64 0, 2
  %104 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 2
  %105 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 0
  %106 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 1
  %107 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 0
  %108 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 1
  %109 = extractvalue { ptr, ptr, i64 } %103, 0
  %110 = extractvalue { ptr, ptr, i64 } %103, 1
  %111 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %109, 0
  %112 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %111, ptr %110, 1
  %113 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %112, i64 0, 2
  %114 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %113, i64 8, 3, 0
  %115 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %114, i64 16, 4, 0
  %116 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %115, i64 16, 3, 1
  %117 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %116, i64 1, 4, 1
  %118 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 0
  %119 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 1
  %120 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %118, 0
  %121 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %120, ptr %119, 1
  %122 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %121, i64 0, 2
  %123 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %122, i64 8, 3, 0
  %124 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %123, i64 16, 4, 0
  %125 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %124, i64 16, 3, 1
  %126 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %125, i64 1, 4, 1
  %127 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 3, 0
  %128 = mul i64 1, %127
  %129 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 3, 1
  %130 = mul i64 %128, %129
  %131 = mul i64 %130, 4
  %132 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 1
  %133 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 2
  %134 = getelementptr float, ptr %132, i64 %133
  %135 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %126, 1
  %136 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %126, 2
  %137 = getelementptr float, ptr %135, i64 %136
  call void @llvm.memcpy.p0.p0.i64(ptr %137, ptr %134, i64 %131, i1 false)
  %138 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 1
  %139 = ptrtoint ptr %138 to i64
  %140 = inttoptr i64 %139 to ptr
  %141 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %142 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %143 = insertvalue { ptr, ptr, i64 } poison, ptr %141, 0
  %144 = insertvalue { ptr, ptr, i64 } %143, ptr %142, 1
  %145 = insertvalue { ptr, ptr, i64 } %144, i64 0, 2
  %146 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %147 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %148 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %149 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %150 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %151 = extractvalue { ptr, ptr, i64 } %145, 0
  %152 = extractvalue { ptr, ptr, i64 } %145, 1
  %153 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %151, 0
  %154 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %153, ptr %152, 1
  %155 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %154, i64 0, 2
  %156 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %155, i64 16, 3, 0
  %157 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %156, i64 16, 4, 0
  %158 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %157, i64 8, 3, 1
  %159 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %158, i64 1, 4, 1
  %160 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 0
  %161 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 1
  %162 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %160, 0
  %163 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %162, ptr %161, 1
  %164 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %163, i64 0, 2
  %165 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %164, i64 16, 3, 0
  %166 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %165, i64 8, 4, 0
  %167 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %166, i64 8, 3, 1
  %168 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %167, i64 1, 4, 1
  %169 = call ptr @llvm.stacksave.p0()
  %170 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %159, ptr %170, align 8
  %171 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %170, 1
  %172 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %168, ptr %172, align 8
  %173 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %172, 1
  %174 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %171, ptr %174, align 8
  %175 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %173, ptr %175, align 8
  call void @memrefCopy(i64 4, ptr %174, ptr %175)
  call void @llvm.stackrestore.p0(ptr %169)
  %176 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 1
  %177 = ptrtoint ptr %176 to i64
  %178 = inttoptr i64 %177 to ptr
  %179 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 8, i32 16, i32 8, ptr %140, ptr %178, ptr %98, i32 0, i32 0, i32 125)
  %180 = call ptr @llvm.stacksave.p0()
  %181 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %88, ptr %181, align 8
  %182 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %181, 1
  %183 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %79, ptr %183, align 8
  %184 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %183, 1
  %185 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %182, ptr %185, align 8
  %186 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %184, ptr %186, align 8
  call void @memrefCopy(i64 4, ptr %185, ptr %186)
  call void @llvm.stackrestore.p0(ptr %180)
  %187 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %188 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %189 = insertvalue { ptr, ptr, i64 } poison, ptr %187, 0
  %190 = insertvalue { ptr, ptr, i64 } %189, ptr %188, 1
  %191 = insertvalue { ptr, ptr, i64 } %190, i64 0, 2
  %192 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %193 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %194 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %195 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %196 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %197 = extractvalue { ptr, ptr, i64 } %191, 0
  %198 = extractvalue { ptr, ptr, i64 } %191, 1
  %199 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %197, 0
  %200 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %199, ptr %198, 1
  %201 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %200, i64 8, 2
  %202 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %201, i64 8, 3, 0
  %203 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %202, i64 16, 4, 0
  %204 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %203, i64 8, 3, 1
  %205 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %204, i64 1, 4, 1
  %206 = call ptr @llvm.stacksave.p0()
  %207 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %205, ptr %207, align 8
  %208 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %207, 1
  %209 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %88, ptr %209, align 8
  %210 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %209, 1
  %211 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %208, ptr %211, align 8
  %212 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %210, ptr %212, align 8
  call void @memrefCopy(i64 4, ptr %211, ptr %212)
  call void @llvm.stackrestore.p0(ptr %206)
  %213 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 3, 0
  %214 = mul i64 1, %213
  %215 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 3, 1
  %216 = mul i64 %214, %215
  %217 = mul i64 %216, 4
  %218 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 1
  %219 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %117, 2
  %220 = getelementptr float, ptr %218, i64 %219
  %221 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %126, 1
  %222 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %126, 2
  %223 = getelementptr float, ptr %221, i64 %222
  call void @llvm.memcpy.p0.p0.i64(ptr %223, ptr %220, i64 %217, i1 false)
  %224 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %225 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %226 = insertvalue { ptr, ptr, i64 } poison, ptr %224, 0
  %227 = insertvalue { ptr, ptr, i64 } %226, ptr %225, 1
  %228 = insertvalue { ptr, ptr, i64 } %227, i64 0, 2
  %229 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %230 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %231 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %232 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %233 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %234 = extractvalue { ptr, ptr, i64 } %228, 0
  %235 = extractvalue { ptr, ptr, i64 } %228, 1
  %236 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %234, 0
  %237 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %236, ptr %235, 1
  %238 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %237, i64 8, 2
  %239 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %238, i64 16, 3, 0
  %240 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %239, i64 16, 4, 0
  %241 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %240, i64 8, 3, 1
  %242 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %241, i64 1, 4, 1
  %243 = call ptr @llvm.stacksave.p0()
  %244 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %242, ptr %244, align 8
  %245 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %244, 1
  %246 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %168, ptr %246, align 8
  %247 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %246, 1
  %248 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %245, ptr %248, align 8
  %249 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %247, ptr %249, align 8
  call void @memrefCopy(i64 4, ptr %248, ptr %249)
  call void @llvm.stackrestore.p0(ptr %243)
  %250 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 8, i32 16, i32 8, ptr %140, ptr %178, ptr %98, i32 0, i32 125, i32 125)
  %251 = call ptr @llvm.stacksave.p0()
  %252 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %88, ptr %252, align 8
  %253 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %252, 1
  %254 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %205, ptr %254, align 8
  %255 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %254, 1
  %256 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %253, ptr %256, align 8
  %257 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %255, ptr %257, align 8
  call void @memrefCopy(i64 4, ptr %256, ptr %257)
  call void @llvm.stackrestore.p0(ptr %251)
  %258 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %259 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %260 = insertvalue { ptr, ptr, i64 } poison, ptr %258, 0
  %261 = insertvalue { ptr, ptr, i64 } %260, ptr %259, 1
  %262 = insertvalue { ptr, ptr, i64 } %261, i64 0, 2
  %263 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %264 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %265 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %266 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %267 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %268 = extractvalue { ptr, ptr, i64 } %262, 0
  %269 = extractvalue { ptr, ptr, i64 } %262, 1
  %270 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %268, 0
  %271 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %270, ptr %269, 1
  %272 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %271, i64 128, 2
  %273 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %272, i64 4, 3, 0
  %274 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %273, i64 16, 4, 0
  %275 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %274, i64 4, 3, 1
  %276 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %275, i64 1, 4, 1
  %277 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 0
  %278 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 1
  %279 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %277, 0
  %280 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %279, ptr %278, 1
  %281 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %280, i64 0, 2
  %282 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %281, i64 4, 3, 0
  %283 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %282, i64 4, 4, 0
  %284 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %283, i64 4, 3, 1
  %285 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %284, i64 1, 4, 1
  %286 = call ptr @llvm.stacksave.p0()
  %287 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %276, ptr %287, align 8
  %288 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %287, 1
  %289 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %289, align 8
  %290 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %289, 1
  %291 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %288, ptr %291, align 8
  %292 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %290, ptr %292, align 8
  call void @memrefCopy(i64 4, ptr %291, ptr %292)
  call void @llvm.stackrestore.p0(ptr %286)
  %293 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %60, 1
  %294 = ptrtoint ptr %293 to i64
  %295 = inttoptr i64 %294 to ptr
  %296 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 0
  %297 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 1
  %298 = insertvalue { ptr, ptr, i64 } poison, ptr %296, 0
  %299 = insertvalue { ptr, ptr, i64 } %298, ptr %297, 1
  %300 = insertvalue { ptr, ptr, i64 } %299, i64 0, 2
  %301 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 2
  %302 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 0
  %303 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 1
  %304 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 0
  %305 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 1
  %306 = extractvalue { ptr, ptr, i64 } %300, 0
  %307 = extractvalue { ptr, ptr, i64 } %300, 1
  %308 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %306, 0
  %309 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %308, ptr %307, 1
  %310 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %309, i64 128, 2
  %311 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %310, i64 4, 3, 0
  %312 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %311, i64 16, 4, 0
  %313 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %312, i64 16, 3, 1
  %314 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %313, i64 1, 4, 1
  %315 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 0
  %316 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 1
  %317 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %315, 0
  %318 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %317, ptr %316, 1
  %319 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %318, i64 0, 2
  %320 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %319, i64 4, 3, 0
  %321 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %320, i64 16, 4, 0
  %322 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %321, i64 16, 3, 1
  %323 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %322, i64 1, 4, 1
  %324 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 0
  %325 = mul i64 1, %324
  %326 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 1
  %327 = mul i64 %325, %326
  %328 = mul i64 %327, 4
  %329 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 1
  %330 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 2
  %331 = getelementptr float, ptr %329, i64 %330
  %332 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %333 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %334 = getelementptr float, ptr %332, i64 %333
  call void @llvm.memcpy.p0.p0.i64(ptr %334, ptr %331, i64 %328, i1 false)
  %335 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %48, 1
  %336 = ptrtoint ptr %335 to i64
  %337 = inttoptr i64 %336 to ptr
  %338 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %339 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %340 = insertvalue { ptr, ptr, i64 } poison, ptr %338, 0
  %341 = insertvalue { ptr, ptr, i64 } %340, ptr %339, 1
  %342 = insertvalue { ptr, ptr, i64 } %341, i64 0, 2
  %343 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %344 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %345 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %346 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %347 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %348 = extractvalue { ptr, ptr, i64 } %342, 0
  %349 = extractvalue { ptr, ptr, i64 } %342, 1
  %350 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %348, 0
  %351 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %350, ptr %349, 1
  %352 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %351, i64 0, 2
  %353 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %352, i64 16, 3, 0
  %354 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %353, i64 16, 4, 0
  %355 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %354, i64 4, 3, 1
  %356 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %355, i64 1, 4, 1
  %357 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 0
  %358 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 1
  %359 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %357, 0
  %360 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %359, ptr %358, 1
  %361 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %360, i64 0, 2
  %362 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %361, i64 16, 3, 0
  %363 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %362, i64 4, 4, 0
  %364 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %363, i64 4, 3, 1
  %365 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %364, i64 1, 4, 1
  %366 = call ptr @llvm.stacksave.p0()
  %367 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %356, ptr %367, align 8
  %368 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %367, 1
  %369 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %369, align 8
  %370 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %369, 1
  %371 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %368, ptr %371, align 8
  %372 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %370, ptr %372, align 8
  call void @memrefCopy(i64 4, ptr %371, ptr %372)
  call void @llvm.stackrestore.p0(ptr %366)
  %373 = extractvalue { ptr, ptr, i64, [1 x i64], [1 x i64] } %54, 1
  %374 = ptrtoint ptr %373 to i64
  %375 = inttoptr i64 %374 to ptr
  %376 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 1, i32 0, i32 117)
  %377 = call ptr @llvm.stacksave.p0()
  %378 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %378, align 8
  %379 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %378, 1
  %380 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %276, ptr %380, align 8
  %381 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %380, 1
  %382 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %379, ptr %382, align 8
  %383 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %381, ptr %383, align 8
  call void @memrefCopy(i64 4, ptr %382, ptr %383)
  call void @llvm.stackrestore.p0(ptr %377)
  %384 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %385 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %386 = insertvalue { ptr, ptr, i64 } poison, ptr %384, 0
  %387 = insertvalue { ptr, ptr, i64 } %386, ptr %385, 1
  %388 = insertvalue { ptr, ptr, i64 } %387, i64 0, 2
  %389 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %390 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %391 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %392 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %393 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %394 = extractvalue { ptr, ptr, i64 } %388, 0
  %395 = extractvalue { ptr, ptr, i64 } %388, 1
  %396 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %394, 0
  %397 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %396, ptr %395, 1
  %398 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %397, i64 132, 2
  %399 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %398, i64 4, 3, 0
  %400 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %399, i64 16, 4, 0
  %401 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %400, i64 4, 3, 1
  %402 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %401, i64 1, 4, 1
  %403 = call ptr @llvm.stacksave.p0()
  %404 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %402, ptr %404, align 8
  %405 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %404, 1
  %406 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %406, align 8
  %407 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %406, 1
  %408 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %405, ptr %408, align 8
  %409 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %407, ptr %409, align 8
  call void @memrefCopy(i64 4, ptr %408, ptr %409)
  call void @llvm.stackrestore.p0(ptr %403)
  %410 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 0
  %411 = mul i64 1, %410
  %412 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 1
  %413 = mul i64 %411, %412
  %414 = mul i64 %413, 4
  %415 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 1
  %416 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 2
  %417 = getelementptr float, ptr %415, i64 %416
  %418 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %419 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %420 = getelementptr float, ptr %418, i64 %419
  call void @llvm.memcpy.p0.p0.i64(ptr %420, ptr %417, i64 %414, i1 false)
  %421 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %422 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %423 = insertvalue { ptr, ptr, i64 } poison, ptr %421, 0
  %424 = insertvalue { ptr, ptr, i64 } %423, ptr %422, 1
  %425 = insertvalue { ptr, ptr, i64 } %424, i64 0, 2
  %426 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %427 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %428 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %429 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %430 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %431 = extractvalue { ptr, ptr, i64 } %425, 0
  %432 = extractvalue { ptr, ptr, i64 } %425, 1
  %433 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %431, 0
  %434 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %433, ptr %432, 1
  %435 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %434, i64 4, 2
  %436 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %435, i64 16, 3, 0
  %437 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %436, i64 16, 4, 0
  %438 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %437, i64 4, 3, 1
  %439 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %438, i64 1, 4, 1
  %440 = call ptr @llvm.stacksave.p0()
  %441 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %439, ptr %441, align 8
  %442 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %441, 1
  %443 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %443, align 8
  %444 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %443, 1
  %445 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %442, ptr %445, align 8
  %446 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %444, ptr %446, align 8
  call void @memrefCopy(i64 4, ptr %445, ptr %446)
  call void @llvm.stackrestore.p0(ptr %440)
  %447 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 2, i32 0, i32 117)
  %448 = call ptr @llvm.stacksave.p0()
  %449 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %449, align 8
  %450 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %449, 1
  %451 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %402, ptr %451, align 8
  %452 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %451, 1
  %453 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %450, ptr %453, align 8
  %454 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %452, ptr %454, align 8
  call void @memrefCopy(i64 4, ptr %453, ptr %454)
  call void @llvm.stackrestore.p0(ptr %448)
  %455 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %456 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %457 = insertvalue { ptr, ptr, i64 } poison, ptr %455, 0
  %458 = insertvalue { ptr, ptr, i64 } %457, ptr %456, 1
  %459 = insertvalue { ptr, ptr, i64 } %458, i64 0, 2
  %460 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %461 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %462 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %463 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %464 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %465 = extractvalue { ptr, ptr, i64 } %459, 0
  %466 = extractvalue { ptr, ptr, i64 } %459, 1
  %467 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %465, 0
  %468 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %467, ptr %466, 1
  %469 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %468, i64 136, 2
  %470 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %469, i64 4, 3, 0
  %471 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %470, i64 16, 4, 0
  %472 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %471, i64 4, 3, 1
  %473 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %472, i64 1, 4, 1
  %474 = call ptr @llvm.stacksave.p0()
  %475 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %473, ptr %475, align 8
  %476 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %475, 1
  %477 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %477, align 8
  %478 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %477, 1
  %479 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %476, ptr %479, align 8
  %480 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %478, ptr %480, align 8
  call void @memrefCopy(i64 4, ptr %479, ptr %480)
  call void @llvm.stackrestore.p0(ptr %474)
  %481 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 0
  %482 = mul i64 1, %481
  %483 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 1
  %484 = mul i64 %482, %483
  %485 = mul i64 %484, 4
  %486 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 1
  %487 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 2
  %488 = getelementptr float, ptr %486, i64 %487
  %489 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %490 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %491 = getelementptr float, ptr %489, i64 %490
  call void @llvm.memcpy.p0.p0.i64(ptr %491, ptr %488, i64 %485, i1 false)
  %492 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %493 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %494 = insertvalue { ptr, ptr, i64 } poison, ptr %492, 0
  %495 = insertvalue { ptr, ptr, i64 } %494, ptr %493, 1
  %496 = insertvalue { ptr, ptr, i64 } %495, i64 0, 2
  %497 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %498 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %499 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %500 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %501 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %502 = extractvalue { ptr, ptr, i64 } %496, 0
  %503 = extractvalue { ptr, ptr, i64 } %496, 1
  %504 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %502, 0
  %505 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %504, ptr %503, 1
  %506 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %505, i64 8, 2
  %507 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %506, i64 16, 3, 0
  %508 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %507, i64 16, 4, 0
  %509 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %508, i64 4, 3, 1
  %510 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %509, i64 1, 4, 1
  %511 = call ptr @llvm.stacksave.p0()
  %512 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %510, ptr %512, align 8
  %513 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %512, 1
  %514 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %514, align 8
  %515 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %514, 1
  %516 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %513, ptr %516, align 8
  %517 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %515, ptr %517, align 8
  call void @memrefCopy(i64 4, ptr %516, ptr %517)
  call void @llvm.stackrestore.p0(ptr %511)
  %518 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 3, i32 0, i32 117)
  %519 = call ptr @llvm.stacksave.p0()
  %520 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %520, align 8
  %521 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %520, 1
  %522 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %473, ptr %522, align 8
  %523 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %522, 1
  %524 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %521, ptr %524, align 8
  %525 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %523, ptr %525, align 8
  call void @memrefCopy(i64 4, ptr %524, ptr %525)
  call void @llvm.stackrestore.p0(ptr %519)
  %526 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %527 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %528 = insertvalue { ptr, ptr, i64 } poison, ptr %526, 0
  %529 = insertvalue { ptr, ptr, i64 } %528, ptr %527, 1
  %530 = insertvalue { ptr, ptr, i64 } %529, i64 0, 2
  %531 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %532 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %533 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %534 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %535 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %536 = extractvalue { ptr, ptr, i64 } %530, 0
  %537 = extractvalue { ptr, ptr, i64 } %530, 1
  %538 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %536, 0
  %539 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %538, ptr %537, 1
  %540 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %539, i64 140, 2
  %541 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %540, i64 4, 3, 0
  %542 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %541, i64 16, 4, 0
  %543 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %542, i64 4, 3, 1
  %544 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %543, i64 1, 4, 1
  %545 = call ptr @llvm.stacksave.p0()
  %546 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %544, ptr %546, align 8
  %547 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %546, 1
  %548 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %548, align 8
  %549 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %548, 1
  %550 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %547, ptr %550, align 8
  %551 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %549, ptr %551, align 8
  call void @memrefCopy(i64 4, ptr %550, ptr %551)
  call void @llvm.stackrestore.p0(ptr %545)
  %552 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 0
  %553 = mul i64 1, %552
  %554 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 3, 1
  %555 = mul i64 %553, %554
  %556 = mul i64 %555, 4
  %557 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 1
  %558 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %314, 2
  %559 = getelementptr float, ptr %557, i64 %558
  %560 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %561 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %562 = getelementptr float, ptr %560, i64 %561
  call void @llvm.memcpy.p0.p0.i64(ptr %562, ptr %559, i64 %556, i1 false)
  %563 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 0
  %564 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 1
  %565 = insertvalue { ptr, ptr, i64 } poison, ptr %563, 0
  %566 = insertvalue { ptr, ptr, i64 } %565, ptr %564, 1
  %567 = insertvalue { ptr, ptr, i64 } %566, i64 0, 2
  %568 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 2
  %569 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 0
  %570 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 3, 1
  %571 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 0
  %572 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %35, 4, 1
  %573 = extractvalue { ptr, ptr, i64 } %567, 0
  %574 = extractvalue { ptr, ptr, i64 } %567, 1
  %575 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %573, 0
  %576 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %575, ptr %574, 1
  %577 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %576, i64 12, 2
  %578 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %577, i64 16, 3, 0
  %579 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %578, i64 16, 4, 0
  %580 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %579, i64 4, 3, 1
  %581 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %580, i64 1, 4, 1
  %582 = call ptr @llvm.stacksave.p0()
  %583 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %581, ptr %583, align 8
  %584 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %583, 1
  %585 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %585, align 8
  %586 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %585, 1
  %587 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %584, ptr %587, align 8
  %588 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %586, ptr %588, align 8
  call void @memrefCopy(i64 4, ptr %587, ptr %588)
  call void @llvm.stackrestore.p0(ptr %582)
  %589 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 1, i32 117, i32 117)
  %590 = call ptr @llvm.stacksave.p0()
  %591 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %591, align 8
  %592 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %591, 1
  %593 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %544, ptr %593, align 8
  %594 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %593, 1
  %595 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %592, ptr %595, align 8
  %596 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %594, ptr %596, align 8
  call void @memrefCopy(i64 4, ptr %595, ptr %596)
  call void @llvm.stackrestore.p0(ptr %590)
  %597 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %598 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %599 = insertvalue { ptr, ptr, i64 } poison, ptr %597, 0
  %600 = insertvalue { ptr, ptr, i64 } %599, ptr %598, 1
  %601 = insertvalue { ptr, ptr, i64 } %600, i64 0, 2
  %602 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %603 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %604 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %605 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %606 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %607 = extractvalue { ptr, ptr, i64 } %601, 0
  %608 = extractvalue { ptr, ptr, i64 } %601, 1
  %609 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %607, 0
  %610 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %609, ptr %608, 1
  %611 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %610, i64 192, 2
  %612 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %611, i64 4, 3, 0
  %613 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %612, i64 16, 4, 0
  %614 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %613, i64 4, 3, 1
  %615 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %614, i64 1, 4, 1
  %616 = call ptr @llvm.stacksave.p0()
  %617 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %615, ptr %617, align 8
  %618 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %617, 1
  %619 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %619, align 8
  %620 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %619, 1
  %621 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %618, ptr %621, align 8
  %622 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %620, ptr %622, align 8
  call void @memrefCopy(i64 4, ptr %621, ptr %622)
  call void @llvm.stackrestore.p0(ptr %616)
  %623 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 0
  %624 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 1
  %625 = insertvalue { ptr, ptr, i64 } poison, ptr %623, 0
  %626 = insertvalue { ptr, ptr, i64 } %625, ptr %624, 1
  %627 = insertvalue { ptr, ptr, i64 } %626, i64 0, 2
  %628 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 2
  %629 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 0
  %630 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 3, 1
  %631 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 0
  %632 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %42, 4, 1
  %633 = extractvalue { ptr, ptr, i64 } %627, 0
  %634 = extractvalue { ptr, ptr, i64 } %627, 1
  %635 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %633, 0
  %636 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %635, ptr %634, 1
  %637 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %636, i64 192, 2
  %638 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %637, i64 4, 3, 0
  %639 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %638, i64 16, 4, 0
  %640 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %639, i64 16, 3, 1
  %641 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %640, i64 1, 4, 1
  %642 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 0
  %643 = mul i64 1, %642
  %644 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 1
  %645 = mul i64 %643, %644
  %646 = mul i64 %645, 4
  %647 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 1
  %648 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 2
  %649 = getelementptr float, ptr %647, i64 %648
  %650 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %651 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %652 = getelementptr float, ptr %650, i64 %651
  call void @llvm.memcpy.p0.p0.i64(ptr %652, ptr %649, i64 %646, i1 false)
  %653 = call ptr @llvm.stacksave.p0()
  %654 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %356, ptr %654, align 8
  %655 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %654, 1
  %656 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %656, align 8
  %657 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %656, 1
  %658 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %655, ptr %658, align 8
  %659 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %657, ptr %659, align 8
  call void @memrefCopy(i64 4, ptr %658, ptr %659)
  call void @llvm.stackrestore.p0(ptr %653)
  %660 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 2, i32 117, i32 117)
  %661 = call ptr @llvm.stacksave.p0()
  %662 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %662, align 8
  %663 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %662, 1
  %664 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %615, ptr %664, align 8
  %665 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %664, 1
  %666 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %663, ptr %666, align 8
  %667 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %665, ptr %667, align 8
  call void @memrefCopy(i64 4, ptr %666, ptr %667)
  call void @llvm.stackrestore.p0(ptr %661)
  %668 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %669 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %670 = insertvalue { ptr, ptr, i64 } poison, ptr %668, 0
  %671 = insertvalue { ptr, ptr, i64 } %670, ptr %669, 1
  %672 = insertvalue { ptr, ptr, i64 } %671, i64 0, 2
  %673 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %674 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %675 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %676 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %677 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %678 = extractvalue { ptr, ptr, i64 } %672, 0
  %679 = extractvalue { ptr, ptr, i64 } %672, 1
  %680 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %678, 0
  %681 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %680, ptr %679, 1
  %682 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %681, i64 196, 2
  %683 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %682, i64 4, 3, 0
  %684 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %683, i64 16, 4, 0
  %685 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %684, i64 4, 3, 1
  %686 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %685, i64 1, 4, 1
  %687 = call ptr @llvm.stacksave.p0()
  %688 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %686, ptr %688, align 8
  %689 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %688, 1
  %690 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %690, align 8
  %691 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %690, 1
  %692 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %689, ptr %692, align 8
  %693 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %691, ptr %693, align 8
  call void @memrefCopy(i64 4, ptr %692, ptr %693)
  call void @llvm.stackrestore.p0(ptr %687)
  %694 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 0
  %695 = mul i64 1, %694
  %696 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 1
  %697 = mul i64 %695, %696
  %698 = mul i64 %697, 4
  %699 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 1
  %700 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 2
  %701 = getelementptr float, ptr %699, i64 %700
  %702 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %703 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %704 = getelementptr float, ptr %702, i64 %703
  call void @llvm.memcpy.p0.p0.i64(ptr %704, ptr %701, i64 %698, i1 false)
  %705 = call ptr @llvm.stacksave.p0()
  %706 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %439, ptr %706, align 8
  %707 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %706, 1
  %708 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %708, align 8
  %709 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %708, 1
  %710 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %707, ptr %710, align 8
  %711 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %709, ptr %711, align 8
  call void @memrefCopy(i64 4, ptr %710, ptr %711)
  call void @llvm.stackrestore.p0(ptr %705)
  %712 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 3, i32 117, i32 117)
  %713 = call ptr @llvm.stacksave.p0()
  %714 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %714, align 8
  %715 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %714, 1
  %716 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %686, ptr %716, align 8
  %717 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %716, 1
  %718 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %715, ptr %718, align 8
  %719 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %717, ptr %719, align 8
  call void @memrefCopy(i64 4, ptr %718, ptr %719)
  call void @llvm.stackrestore.p0(ptr %713)
  %720 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %721 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %722 = insertvalue { ptr, ptr, i64 } poison, ptr %720, 0
  %723 = insertvalue { ptr, ptr, i64 } %722, ptr %721, 1
  %724 = insertvalue { ptr, ptr, i64 } %723, i64 0, 2
  %725 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %726 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %727 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %728 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %729 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %730 = extractvalue { ptr, ptr, i64 } %724, 0
  %731 = extractvalue { ptr, ptr, i64 } %724, 1
  %732 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %730, 0
  %733 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %732, ptr %731, 1
  %734 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %733, i64 200, 2
  %735 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %734, i64 4, 3, 0
  %736 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %735, i64 16, 4, 0
  %737 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %736, i64 4, 3, 1
  %738 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %737, i64 1, 4, 1
  %739 = call ptr @llvm.stacksave.p0()
  %740 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %738, ptr %740, align 8
  %741 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %740, 1
  %742 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %742, align 8
  %743 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %742, 1
  %744 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %741, ptr %744, align 8
  %745 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %743, ptr %745, align 8
  call void @memrefCopy(i64 4, ptr %744, ptr %745)
  call void @llvm.stackrestore.p0(ptr %739)
  %746 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 0
  %747 = mul i64 1, %746
  %748 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 1
  %749 = mul i64 %747, %748
  %750 = mul i64 %749, 4
  %751 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 1
  %752 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 2
  %753 = getelementptr float, ptr %751, i64 %752
  %754 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %755 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %756 = getelementptr float, ptr %754, i64 %755
  call void @llvm.memcpy.p0.p0.i64(ptr %756, ptr %753, i64 %750, i1 false)
  %757 = call ptr @llvm.stacksave.p0()
  %758 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %510, ptr %758, align 8
  %759 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %758, 1
  %760 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %760, align 8
  %761 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %760, 1
  %762 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %759, ptr %762, align 8
  %763 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %761, ptr %763, align 8
  call void @memrefCopy(i64 4, ptr %762, ptr %763)
  call void @llvm.stackrestore.p0(ptr %757)
  %764 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 1, i32 234, i32 117)
  %765 = call ptr @llvm.stacksave.p0()
  %766 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %766, align 8
  %767 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %766, 1
  %768 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %738, ptr %768, align 8
  %769 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %768, 1
  %770 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %767, ptr %770, align 8
  %771 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %769, ptr %771, align 8
  call void @memrefCopy(i64 4, ptr %770, ptr %771)
  call void @llvm.stackrestore.p0(ptr %765)
  %772 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 0
  %773 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 1
  %774 = insertvalue { ptr, ptr, i64 } poison, ptr %772, 0
  %775 = insertvalue { ptr, ptr, i64 } %774, ptr %773, 1
  %776 = insertvalue { ptr, ptr, i64 } %775, i64 0, 2
  %777 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 2
  %778 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 0
  %779 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 3, 1
  %780 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 0
  %781 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %28, 4, 1
  %782 = extractvalue { ptr, ptr, i64 } %776, 0
  %783 = extractvalue { ptr, ptr, i64 } %776, 1
  %784 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } poison, ptr %782, 0
  %785 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %784, ptr %783, 1
  %786 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %785, i64 204, 2
  %787 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %786, i64 4, 3, 0
  %788 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %787, i64 16, 4, 0
  %789 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %788, i64 4, 3, 1
  %790 = insertvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %789, i64 1, 4, 1
  %791 = call ptr @llvm.stacksave.p0()
  %792 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %790, ptr %792, align 8
  %793 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %792, 1
  %794 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %794, align 8
  %795 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %794, 1
  %796 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %793, ptr %796, align 8
  %797 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %795, ptr %797, align 8
  call void @memrefCopy(i64 4, ptr %796, ptr %797)
  call void @llvm.stackrestore.p0(ptr %791)
  %798 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 0
  %799 = mul i64 1, %798
  %800 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 3, 1
  %801 = mul i64 %799, %800
  %802 = mul i64 %801, 4
  %803 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 1
  %804 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %641, 2
  %805 = getelementptr float, ptr %803, i64 %804
  %806 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 1
  %807 = extractvalue { ptr, ptr, i64, [2 x i64], [2 x i64] } %323, 2
  %808 = getelementptr float, ptr %806, i64 %807
  call void @llvm.memcpy.p0.p0.i64(ptr %808, ptr %805, i64 %802, i1 false)
  %809 = call ptr @llvm.stacksave.p0()
  %810 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %581, ptr %810, align 8
  %811 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %810, 1
  %812 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %365, ptr %812, align 8
  %813 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %812, 1
  %814 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %811, ptr %814, align 8
  %815 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %813, ptr %815, align 8
  call void @memrefCopy(i64 4, ptr %814, ptr %815)
  call void @llvm.stackrestore.p0(ptr %809)
  %816 = call i32 @fpga_matmul_tiled_auto_scheduled(i32 4, i32 16, i32 4, ptr %337, ptr %375, ptr %295, i32 2, i32 234, i32 117)
  %817 = call ptr @llvm.stacksave.p0()
  %818 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %285, ptr %818, align 8
  %819 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %818, 1
  %820 = alloca { ptr, ptr, i64, [2 x i64], [2 x i64] }, i64 1, align 8
  store { ptr, ptr, i64, [2 x i64], [2 x i64] } %790, ptr %820, align 8
  %821 = insertvalue { i64, ptr } { i64 2, ptr poison }, ptr %820, 1
  %822 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %819, ptr %822, align 8
  %823 = alloca { i64, ptr }, i64 1, align 8
  store { i64, ptr } %821, ptr %823, align 8
  call void @memrefCopy(i64 4, ptr %822, ptr %823)
  call void @llvm.stackrestore.p0(ptr %817)
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind willreturn
declare ptr @llvm.stacksave.p0() #0

; Function Attrs: nocallback nofree nosync nounwind willreturn
declare void @llvm.stackrestore.p0(ptr) #0

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.memcpy.p0.p0.i64(ptr noalias writeonly captures(none), ptr noalias readonly captures(none), i64, i1 immarg) #1

attributes #0 = { nocallback nofree nosync nounwind willreturn }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
