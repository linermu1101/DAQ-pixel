from sitcpy.rbcp import Rbcp
import time

# 基础地址定义
SYS_BASE_ADDR = 0x0000_0000
DAC_CONFIG_BASE_ADDR = 0x0001_0000
ARRAY_CONFIG_BASE_ADDR = 0x0002_0000
CONFIG_RST_ADDR = 0x0000_0001  # 配置状态复位地址
GATE_CTRL_ADDR = 0x0000_0002  # GATE控制地址
RSTB_CTRL_ADDR = 0x0000_0003  # 芯片RSTB复位控制地址


class ConfigWriter:
    def __init__(self, ip_address="192.168.10.16", timeout=1.0):
        self.ip_address = ip_address
        self.timeout = timeout
        self._rbcp = Rbcp(ip_address)
        print(f"配置客户端初始化完成，连接目标：{ip_address}")

    def _reset_config(self):
        """复位配置状态"""
        try:
            print("\n[步骤1/3] 执行配置复位...")
            self._rbcp.write(CONFIG_RST_ADDR, bytearray.fromhex('01'))
            time.sleep(0.1)

            dac_state = self._rbcp.read(DAC_CONFIG_BASE_ADDR, 1)[0]
            array_state = self._rbcp.read(ARRAY_CONFIG_BASE_ADDR, 1)[0]

            if dac_state == 0 and array_state == 0:
                print("配置状态复位成功")
                return True
            else:
                print(f"复位验证失败（DAC状态：0x{dac_state:02x}，阵列状态：0x{array_state:02x}）")
                return False
        except Exception as e:
            print(f"复位操作失败：{str(e)}")
            return False

    def _config_dac(self):
        """配置DAC寄存器"""
        try:
            print("\n[步骤2/3] 开始配置DAC...")
            # DAC配置参数
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x0, bytearray.fromhex(format(int(130), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x1, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x2, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x3, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x4, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x5, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x6, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x7, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x8, bytearray.fromhex(format(int(110), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x9, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xA, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xB, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xC, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xD, bytearray.fromhex(format(int(84), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xE, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0xF, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x10, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x11, bytearray.fromhex(format(int(5), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x12, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x13, bytearray.fromhex(format(int(20), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x14, bytearray.fromhex(format(int(42), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x15, bytearray.fromhex(format(int(255), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x16, bytearray.fromhex(format(int(255), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x17, bytearray.fromhex(format(int(8), '02x')))
            self._rbcp.write(DAC_CONFIG_BASE_ADDR + 0x1F, bytearray.fromhex('01'))

            # 验证DAC配置
            print("DAC配置验证：")
            for i in range(24):
                val = self._rbcp.read(DAC_CONFIG_BASE_ADDR + i, 1).hex()
                print(f"  地址0x{i:02x}: 0x{val}")
            print("DAC配置完成")
            return True
        except Exception as e:
            print(f"DAC配置失败：{str(e)}")
            return False

    def _config_array(self):
        """配置阵列寄存器"""
        try:
            print("\n[步骤3/3] 开始配置阵列...")
            self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x1F, bytearray.fromhex('00'))
            self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x1F, bytearray.fromhex('02'))
            time.sleep(0.15)

            # 配置阵列行列
            print("  正在配置阵列（128行×24列）...")
            for row in range(128):
                for col in range(24):
                    self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x3, bytearray.fromhex('00'))  # Cal_enable
                    self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x4, bytearray.fromhex('00'))  # pol<1:0>
                    self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x5, bytearray.fromhex('00'))  # VthD1<4:0>
                    self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x6, bytearray.fromhex('00'))  # VthD2<4:0>

                    self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x1F, bytearray.fromhex('03'))
                if (row + 1) % 10 == 0:
                    print(f"  已配置 {row + 1}/128 行")

            self._rbcp.write(ARRAY_CONFIG_BASE_ADDR + 0x1F, bytearray.fromhex('00'))
            time.sleep(0.05)
            print("阵列配置完成")
            return True
        except Exception as e:
            print(f"阵列配置失败：{str(e)}")
            return False

    def set_gate(self, value):
        """控制GATE电平"""
        if value not in (0, 1):
            print("GATE值必须为0或1")
            return False

        try:
            self._rbcp.write(GATE_CTRL_ADDR, bytearray.fromhex(f"{value:02x}"))
            print(f"已向GATE控制地址0x{GATE_CTRL_ADDR:08x}写入0x{value:02x}")
            return True
        except Exception as e:
            print(f"GATE控制失败：{str(e)}")
            return False

    def reset_chip(self):
        """单独执行芯片复位（优化：延长等待时间，确保复位完成）"""
        try:
            print("\n===== 执行芯片复位 =====")
            # 触发复位
            print(f"向RSTB控制地址0x{RSTB_CTRL_ADDR:08x}写入0x01（触发复位）")
            self._rbcp.write(RSTB_CTRL_ADDR, bytearray.fromhex('01'))
            # 关键优化：等待150ms（匹配Verilog中100ms复位脉冲，留足稳定余量）
            time.sleep(0.5)

            # 验证复位后状态
            rstb_state = self._rbcp.read(RSTB_CTRL_ADDR, 1)[0]
            if rstb_state == 0x01:
                print(f"复位成功！当前RSTB状态：0x{rstb_state:02x}（高电平，芯片正常工作）")
                return True
            else:
                print(f"复位验证失败！当前RSTB状态：0x{rstb_state:02x}（异常电平）")
                return False

        except Exception as e:
            print(f"芯片复位失败：{str(e)}")
            return False

    def run_config(self):
        """完整配置流程：芯片复位→配置复位→DAC→阵列（核心修改：前置芯片复位）"""
        print("\n===== 启动完整配置流程 =====")

        # 新增：每次配置前先执行芯片复位
        print("【前置操作】配置前执行芯片复位，确保初始状态一致...")
        if not self.reset_chip():
            print("警告：芯片复位未通过，但仍尝试继续配置（若后续失败请优先排查复位问题）")
        # 复位后等待50ms，确保芯片稳定进入初始状态
        time.sleep(0.5)

        # 原配置流程不变
        if not self._reset_config():
            print("配置流程终止（配置状态复位失败）")
            return False

        if not self._config_dac():
            print("配置流程终止（DAC配置失败）")
            return False

        if not self._config_array():
            print("配置流程终止（阵列配置失败）")
            return False

        print("\n===== 完整配置流程执行完毕 =====")
        return True


# 主程序部分
if __name__ == "__main__":
    # 初始化配置客户端
    config = ConfigWriter(ip_address="192.168.10.16")

    # 等待PLL锁定，完成上电自动复位
    print("等待PLL锁定，完成上电自动复位...")
    time.sleep(0.05)

    # 配置：调用run_config（内部已包含前置芯片复位）
    config.run_config()

    # 设置GATE状态
    config.set_gate(1)

    print("\n所有操作结束")
