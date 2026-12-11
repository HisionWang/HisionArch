package hisionarch.soc

import chisel3._
import chiseltest._
import minixiangshan.backend.decode.LsuOp
import minixiangshan.config._
import minixiangshan.mem.MemData
import minixiangshan.mem.dcache.{MSHREntry, MshrReqType}
import org.scalatest.flatspec.AnyFlatSpec

class StoreMaskHarness extends Module {
  val io = IO(new Bundle {
    val address = Input(UInt(64.W))
    val op = Input(UInt(LsuOp.width.W))
    val data = Input(UInt(64.W))
    val old = Input(UInt(64.W))
    val mask = Output(UInt(64.W))
    val strobe = Output(UInt(8.W))
    val merged = Output(UInt(64.W))
  })
  io.mask := MemData.storeMask(io.address, io.op, 64)
  io.strobe := MemData.storeStrobe(io.address, io.op, 64)
  io.merged := MemData.mergeWord(io.old, io.data, io.address, io.op, 64)
}

class UncachedStoreStrobeSpec extends AnyFlatSpec with ChiselScalatestTester {
  private val allBits = (BigInt(1) << 64) - 1
  private val data = BigInt("88776655183c7e66", 16)
  private def zero(value: Data): Unit = value match {
    case b: Bool => b.poke(false.B)
    case u: UInt => u.poke(0.U)
    case v: Vec[_] => v.foreach(zero)
    case r: Record => r.elements.values.foreach(zero)
    case other => throw new IllegalArgumentException(s"Unsupported input: $other")
  }

  it should "preserve cache bit masks while deriving one enable per byte" in {
    test(new StoreMaskHarness) { dut =>
      val old = BigInt("1122334455667788", 16)
      for ((op, bytes) <- Seq((LsuOp.sb, 1), (LsuOp.sh, 2), (LsuOp.sw, 4), (LsuOp.sd, 8));
           offset <- 0 until 8 by bytes) {
        val mask = ((BigInt(1) << (bytes * 8)) - 1) << (offset * 8)
        val strobe = ((1 << bytes) - 1) << offset
        dut.io.address.poke((BigInt("40010000", 16) + offset).U)
        dut.io.op.poke(op)
        dut.io.data.poke(data.U)
        dut.io.old.poke(old.U)
        dut.io.mask.expect(mask.U)
        dut.io.strobe.expect(strobe.U)
        dut.io.merged.expect(((old & (allBits ^ mask)) | ((data << (offset * 8)) & mask)).U)
      }
    }
  }

  it should "issue correct uncached strobes and retain them under backpressure" in {
    implicit val parameters: Parameters = new Parameters(Map.empty)
    test(new MSHREntry) { dut =>
      dut.io.id.poke(0.U)
      dut.io.req.valid.poke(false.B)
      zero(dut.io.req.bits)
      dut.io.refillWriteAck.poke(false.B)
      dut.io.release.poke(false.B)
      dut.io.l2.read.req.ready.poke(false.B)
      dut.io.l2.read.resp.valid.poke(false.B)
      zero(dut.io.l2.read.resp.bits)
      dut.io.l2.write.req.ready.poke(false.B)
      dut.io.l2.write.done.valid.poke(false.B)
      zero(dut.io.l2.write.done.bits)
      dut.clock.step(2)

      // Test the observed GPIO store first, then every aligned byte lane.
      val cases = Seq((LsuOp.sw, 4, 0)) ++
        (for ((op, bytes) <- Seq((LsuOp.sb, 1), (LsuOp.sh, 2), (LsuOp.sw, 4), (LsuOp.sd, 8));
              offset <- 0 until 8 by bytes) yield (op, bytes, offset))
      for ((op, bytes, offset) <- cases) {
        val address = BigInt("40010000", 16) + offset
        val expectedData = (data & ((BigInt(1) << (bytes * 8)) - 1)) << (offset * 8)
        val expectedStrobe = ((1 << bytes) - 1) << offset
        dut.io.req.ready.expect(true.B)
        dut.io.req.bits.paddr.poke(address.U)
        dut.io.req.bits.reqType.poke(MshrReqType.uncacheWrite)
        dut.io.req.bits.storeData.poke(data.U)
        dut.io.req.bits.lsuOp.poke(op)
        dut.io.req.valid.poke(true.B)
        dut.clock.step()
        dut.io.req.valid.poke(false.B)
        zero(dut.io.req.bits)
        for (_ <- 0 until 3) {
          dut.io.l2.write.req.valid.expect(true.B)
          dut.io.l2.write.req.bits.addr.expect(address.U)
          dut.io.l2.write.req.bits.strb.expect(expectedStrobe.U)
          dut.io.l2.write.req.bits.data.expect(expectedData.U)
          dut.clock.step()
        }
        dut.io.l2.write.req.ready.poke(true.B)
        dut.clock.step()
        dut.io.l2.write.req.ready.poke(false.B)
        dut.io.l2.write.done.ready.expect(true.B)
        dut.io.l2.write.done.valid.poke(true.B)
        dut.clock.step()
        dut.io.l2.write.done.valid.poke(false.B)
        dut.io.done.expect(true.B)
        dut.io.release.poke(true.B)
        dut.clock.step()
        dut.io.release.poke(false.B)
      }
    }
  }
}
