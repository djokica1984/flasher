package com.example.andruinoflash

import android.os.SystemClock
import com.hoho.android.usbserial.driver.UsbSerialPort
import java.io.File
import java.io.IOException
import java.security.MessageDigest

internal class ArduinoIspUploader(
    private val port: UsbSerialPort,
    private val report: (String) -> Unit
) {
    fun identify(): ByteArray {
        enterProgrammingMode()
        return try {
            readSignature()
        } finally {
            leaveProgrammingMode()
        }
    }

    fun flash(
        image: IntelHexImage,
        expectedSignature: ByteArray,
        flashSize: Int,
        pageSize: Int,
        eepromSize: Int
    ) {
        enterProgrammingMode()
        var programmingMode = true
        try {
            val signature = readSignature()
            if (!signature.contentEquals(expectedSignature)) {
                throw IOException(
                    "Target signature is ${signature.toHex()}, expected " +
                        "${expectedSignature.toHex()}; refusing chip erase"
                )
            }
            report("ISP_TARGET signature=${signature.toHex()}")
            setDeviceParameters(pageSize, eepromSize, flashSize)
            report(
                "ISP_IMAGE bytes=${image.byteCount} maxAddress=0x" +
                    image.maxAddress.toString(16).uppercase() +
                    " sha256=${image.sha256}"
            )

            eraseChip()
            report("ISP_ERASE completed")
            SystemClock.sleep(100)

            val pageCount = image.maxAddress / pageSize + 1
            repeat(pageCount) { pageIndex ->
                val address = pageIndex * pageSize
                val expected = image.page(address, pageSize)
                if (expected.any { it != ERASED_BYTE }) {
                    loadAddress(address)
                    val packet = byteArrayOf(
                        STK_PROG_PAGE,
                        (pageSize shr 8).toByte(),
                        pageSize.toByte(),
                        FLASH_MEMORY
                    ) + expected + byteArrayOf(STK_EOP)
                    port.write(packet, WRITE_TIMEOUT_MS)
                    expectOk("program page 0x${address.toString(16)}")
                }

                val actual = readPage(address, pageSize)
                if (!actual.contentEquals(expected)) {
                    val mismatch = expected.indices.first { expected[it] != actual[it] }
                    throw IOException(
                        "Flash verify mismatch at 0x${(address + mismatch).toString(16)}: " +
                            "expected ${expected[mismatch].toHex()}, got ${actual[mismatch].toHex()}"
                    )
                }
                report("ISP_PAGE ${pageIndex + 1}/$pageCount verified")
            }

            leaveProgrammingMode()
            programmingMode = false
        } finally {
            if (programmingMode) {
                try {
                    leaveProgrammingMode()
                } catch (error: IOException) {
                    report("ISP_WARN could not leave programming mode: ${error.message}")
                }
            }
        }
    }

    private fun enterProgrammingMode() {
        port.write(byteArrayOf('0'.code.toByte(), STK_EOP), WRITE_TIMEOUT_MS)
        expectOk("synchronize")
        port.write(byteArrayOf('P'.code.toByte(), STK_EOP), WRITE_TIMEOUT_MS)
        expectOk("enter programming mode")
    }

    private fun leaveProgrammingMode() {
        port.write(byteArrayOf('Q'.code.toByte(), STK_EOP), WRITE_TIMEOUT_MS)
        expectOk("leave programming mode")
    }

    private fun readSignature(): ByteArray {
        port.write(byteArrayOf(STK_READ_SIGN, STK_EOP), WRITE_TIMEOUT_MS)
        val response = readExact(5)
        if (response[0] != STK_INSYNC || response[4] != STK_OK) {
            throw IOException("Invalid STK500 signature response: ${response.toHex()}")
        }
        return response.copyOfRange(1, 4)
    }

    private fun setDeviceParameters(pageSize: Int, eepromSize: Int, flashSize: Int) {
        val parameters = ByteArray(20)
        parameters[12] = (pageSize shr 8).toByte()
        parameters[13] = pageSize.toByte()
        parameters[14] = (eepromSize shr 8).toByte()
        parameters[15] = eepromSize.toByte()
        parameters[16] = (flashSize shr 24).toByte()
        parameters[17] = (flashSize shr 16).toByte()
        parameters[18] = (flashSize shr 8).toByte()
        parameters[19] = flashSize.toByte()
        port.write(
            byteArrayOf('B'.code.toByte()) + parameters + byteArrayOf(STK_EOP),
            WRITE_TIMEOUT_MS
        )
        expectOk("set device parameters")
    }

    private fun eraseChip() {
        port.write(
            byteArrayOf(STK_UNIVERSAL, 0xAC.toByte(), 0x80.toByte(), 0x00, 0x00, STK_EOP),
            WRITE_TIMEOUT_MS
        )
        val response = readExact(3)
        if (response[0] != STK_INSYNC || response[2] != STK_OK) {
            throw IOException("STK500 universal chip erase failed: ${response.toHex()}")
        }
    }

    private fun loadAddress(byteAddress: Int) {
        if (byteAddress and 1 != 0) {
            throw IOException("AVR flash address must be word-aligned: 0x${byteAddress.toString(16)}")
        }
        val wordAddress = byteAddress / 2
        port.write(
            byteArrayOf(
                STK_LOAD_ADDRESS,
                wordAddress.toByte(),
                (wordAddress shr 8).toByte(),
                STK_EOP
            ),
            WRITE_TIMEOUT_MS
        )
        expectOk("set flash address")
    }

    private fun readPage(address: Int, pageSize: Int): ByteArray {
        loadAddress(address)
        port.write(
            byteArrayOf(
                STK_READ_PAGE,
                (pageSize shr 8).toByte(),
                pageSize.toByte(),
                FLASH_MEMORY,
                STK_EOP
            ),
            WRITE_TIMEOUT_MS
        )
        val response = readExact(pageSize + 2)
        if (response[0] != STK_INSYNC || response.last() != STK_OK) {
            throw IOException(
                "Invalid flash read response at 0x${address.toString(16)}: ${response.toHex()}"
            )
        }
        return response.copyOfRange(1, response.lastIndex)
    }

    private fun expectOk(command: String) {
        val response = readExact(2)
        if (response[0] != STK_INSYNC || response[1] != STK_OK) {
            throw IOException("STK500 $command failed: ${response.toHex()}")
        }
    }

    private fun readExact(size: Int): ByteArray {
        val result = ByteArray(size)
        val buffer = ByteArray(minOf(size, 256))
        var offset = 0
        val deadline = SystemClock.elapsedRealtime() + READ_TIMEOUT_MS
        while (offset < size && SystemClock.elapsedRealtime() < deadline) {
            val remaining = (deadline - SystemClock.elapsedRealtime()).coerceAtLeast(1)
            val count = port.read(buffer, minOf(READ_CHUNK_TIMEOUT_MS, remaining.toInt()))
            if (count < 0) {
                throw IOException("Serial read returned an invalid byte count: $count")
            }
            if (count > 0) {
                val copied = minOf(count, size - offset)
                buffer.copyInto(result, offset, 0, copied)
                offset += copied
            }
        }
        if (offset != size) {
            throw IOException("Timed out reading STK500 response: received $offset of $size bytes")
        }
        return result
    }

    private fun ByteArray.toHex(): String =
        joinToString(" ") { "%02X".format(it.toInt() and 0xFF) }

    private fun Byte.toHex(): String = "%02X".format(toInt() and 0xFF)

    companion object {
        private const val STK_INSYNC: Byte = 0x14
        private const val STK_OK: Byte = 0x10
        private const val STK_EOP: Byte = 0x20
        private const val STK_UNIVERSAL: Byte = 0x56
        private const val STK_LOAD_ADDRESS: Byte = 0x55
        private const val STK_PROG_PAGE: Byte = 0x64
        private const val STK_READ_PAGE: Byte = 0x74
        private const val STK_READ_SIGN: Byte = 0x75
        private const val FLASH_MEMORY: Byte = 0x46
        private const val ERASED_BYTE: Byte = -1
        private const val WRITE_TIMEOUT_MS = 3000
        private const val READ_TIMEOUT_MS = 12000L
        private const val READ_CHUNK_TIMEOUT_MS = 500
    }
}

internal class IntelHexImage private constructor(
    private val bytes: Map<Int, Byte>,
    val byteCount: Int,
    val maxAddress: Int,
    val sha256: String
) {
    fun page(address: Int, pageSize: Int): ByteArray =
        ByteArray(pageSize) { offset -> bytes[address + offset] ?: ERASED_BYTE }

    companion object {
        private const val MAX_HEX_FILE_SIZE = 2 * 1024 * 1024
        private const val MAX_FLASH_SIZE = 0x20000
        private const val ERASED_BYTE = 0xFF.toByte()

        fun read(file: File, flashSize: Int): IntelHexImage {
            if (!file.isFile || !file.canRead()) {
                throw IOException("Intel HEX file is missing or unreadable: ${file.path}")
            }
            if (file.length() !in 1..MAX_HEX_FILE_SIZE.toLong()) {
                throw IOException("Intel HEX file has an invalid or excessive size: ${file.length()}")
            }
            if (flashSize !in 1..MAX_FLASH_SIZE) {
                throw IllegalArgumentException(
                    "Flash size must be from 1 through $MAX_FLASH_SIZE bytes for ArduinoISP"
                )
            }

            val memory = mutableMapOf<Int, Byte>()
            var extendedAddress = 0L
            var eofSeen = false
            file.bufferedReader(Charsets.US_ASCII).useLines { lines ->
                lines.forEachIndexed { index, line ->
                    val lineNumber = index + 1
                    if (eofSeen) {
                        if (line.isNotBlank()) {
                            throw IOException("Intel HEX contains data after EOF at line $lineNumber")
                        }
                        return@forEachIndexed
                    }
                    if (line.isBlank()) return@forEachIndexed
                    if (!line.startsWith(':') || (line.length - 1) % 2 != 0) {
                        throw IOException("Invalid Intel HEX record at line $lineNumber")
                    }
                    val record = ByteArray((line.length - 1) / 2) { byteIndex ->
                        line.substring(1 + byteIndex * 2, 3 + byteIndex * 2)
                            .toIntOrNull(16)
                            ?.toByte()
                            ?: throw IOException("Invalid Intel HEX byte at line $lineNumber")
                    }
                    if (record.size < 5) {
                        throw IOException("Short Intel HEX record at line $lineNumber")
                    }
                    val count = record[0].toInt() and 0xFF
                    if (record.size != count + 5 ||
                        record.sumOf { it.toInt() and 0xFF } and 0xFF != 0
                    ) {
                        throw IOException("Invalid Intel HEX length or checksum at line $lineNumber")
                    }
                    val address =
                        ((record[1].toInt() and 0xFF) shl 8) or (record[2].toInt() and 0xFF)
                    val recordType = record[3].toInt() and 0xFF

                    when (recordType) {
                        0 -> {
                            repeat(count) { offset ->
                                val absoluteAddress = extendedAddress + address + offset
                                if (absoluteAddress >= flashSize) {
                                    throw IOException(
                                        "HEX address 0x${absoluteAddress.toString(16)} " +
                                            "exceeds target flash size 0x${flashSize.toString(16)}"
                                    )
                                }
                                val value = record[4 + offset]
                                val previous = memory.putIfAbsent(absoluteAddress.toInt(), value)
                                if (previous != null && previous != value) {
                                    throw IOException(
                                        "Conflicting Intel HEX data at 0x${absoluteAddress.toString(16)}"
                                    )
                                }
                            }
                        }
                        1 -> {
                            if (count != 0 || address != 0) {
                                throw IOException("Invalid Intel HEX EOF at line $lineNumber")
                            }
                            eofSeen = true
                        }
                        2 -> {
                            if (count != 2) {
                                throw IOException(
                                    "Invalid extended segment address at line $lineNumber"
                                )
                            }
                            extendedAddress =
                                (((record[4].toInt() and 0xFF) shl 8) or
                                    (record[5].toInt() and 0xFF)).toLong() shl 4
                        }
                        4 -> {
                            if (count != 2) {
                                throw IOException(
                                    "Invalid extended linear address at line $lineNumber"
                                )
                            }
                            extendedAddress =
                                (((record[4].toInt() and 0xFF) shl 8) or
                                    (record[5].toInt() and 0xFF)).toLong() shl 16
                        }
                        3, 5 -> {
                            if (count != 4) {
                                throw IOException(
                                    "Invalid Intel HEX start address at line $lineNumber"
                                )
                            }
                        }
                        else -> throw IOException(
                            "Unsupported Intel HEX record type $recordType at line $lineNumber"
                        )
                    }
                }
            }
            if (!eofSeen) throw IOException("Intel HEX has no EOF record")
            if (memory.isEmpty()) throw IOException("Intel HEX contains no flash bytes")

            val digest = MessageDigest.getInstance("SHA-256").digest(file.readBytes())
            val hash = digest.joinToString("") { "%02X".format(it.toInt() and 0xFF) }
            val maxAddress = memory.keys.maxOrNull()
                ?: throw IOException("Intel HEX contains no flash bytes")
            return IntelHexImage(memory, memory.size, maxAddress, hash)
        }
    }
}
